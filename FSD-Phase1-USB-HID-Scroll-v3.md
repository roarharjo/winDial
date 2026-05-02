---
type: project
tags: [winDial, fsd, phase-1]
created: "2026-05-02"
status: active
supersedes: FSD-Fase1-USB-HID-Scroll-v2.md
---

# winDial — FSD Phase 1: USB HID Scroll (v3)

**Goal.** A clean Windows install enumerates the device as a zero-driver HID mouse. CW rotation scrolls down, CCW scrolls up. The display always shows something — scroll feedback while turning, clock while idle. A subtle haptic click fires per detent.

**Non-goals (Phase 1).**
- Composite HID (Mouse + Consumer Control + Dial + Vendor) — Phase 2.
- Touch input handling — initialized only to share the I2C bus.
- Acceleration curves, app-specific scroll modes, customization UI.
- BLE, audio, the secondary ESP32 chip.
- Norwegian characters in UI text (font is ASCII-only — see §10).

This doc is written against actual hardware behavior documented in `TECHNICAL_REFERENCE.md`. Every "must" below corresponds to a failure mode that has been observed.

---

## 1. Phase Objectives

| # | Requirement | Verification |
|---|-------------|-------------|
| 1 | Enumerates as HID without driver install on clean Windows 10/11 | Device Manager: "winDial Scroll Controller" under HID, no warning icons |
| 2 | CW = scroll down, CCW = scroll up | Visible scroll in Chrome, VSCode, File Explorer, Excel |
| 3 | 1 detent → 1 scroll line, no missed steps at slow speeds | Manual count vs. observed scroll |
| 4 | Display never blank | Visual inspection across all states |
| 5 | Reconnect cleanly across replug | 5 replug cycles, no enumeration failures |
| 6 | Survives 10 min mixed use without crash | Stability run (§9) |

A "pass" on Phase 1 means all six are reproducible across two physical devices.

---

## 2. Hardware Constraints (read first)

These are not design choices. They are facts about this board, and §3–§8 are written around them.

| Constraint | Source | Implication for Phase 1 |
|------------|--------|--------------------------|
| ESP32-S3 native USB only on one cable orientation | TECH_REF Device Overview | Flip cable if device doesn't appear. Documented for tester. |
| Encoder is a bidirectional switch, not quadrature | TECH_REF §2 | Direction comes from which channel pulses, not from phase decoding |
| `lv_anim_*` does not render on this hardware | TECH_REF §1, lesson #3 | All animation hand-driven from main loop |
| `lv_refr_now()` blocks for several ms | TECH_REF §3 | Call only on state change, never per loop iteration |
| Touch INT pulses, not level | TECH_REF §3 | Loop must run fast enough to catch pulses (Phase 1 doesn't read touch, but loop budget still matters) |
| Touch and haptic share I2C bus | TECH_REF §5 | `Wire.begin(11, 12)` from `touch_init()`; haptic uses same instance |
| DRV2605 is LRA, library 6 | TECH_REF §4 | ERM/library 1 produces imperceptible effects |
| Montserrat font is ASCII only | TECH_REF §1 | "winDial" text is fine; no æ/ø/å |
| Default Arduino USB stack uses CDC | ESP32-S3 Arduino core | Must compile with `ARDUINO_USB_MODE=0` to use TinyUSB |
| WiFi peak ~300 mA, total ~350 mA | ESP32-S3 datasheet | `bMaxPower=250` (500 mA) leaves ~30% headroom; weak hosts will glitch |

---

## 3. USB Stack — TinyUSB on ESP32-S3 Arduino

### 3.1 Build flags (platformio.ini)

```ini
[env:knob]
platform  = espressif32@6.6.0
board     = esp32-s3-devkitc-1
framework = arduino

build_flags =
    -DARDUINO_USB_MODE=0          ; disable Arduino's default CDC stack
    -DARDUINO_USB_CDC_ON_BOOT=0   ; no serial-over-USB
    ; ... existing LVGL/display/PSRAM flags ...
```

Without these, TinyUSB never registers and the device enumerates as the default Arduino CDC. **This is the single most common reason Phase 1 firmware appears to "do nothing" after flashing.**

### 3.2 tusb_config.h

```c
#define CFG_TUD_HID            1
#define CFG_TUD_HID_EP_BUFSIZE 16
```

Single HID interface, no composite. Composite arrives in Phase 2.

### 3.3 Required files

| File | Role |
|------|------|
| `tusb_config.h` | Feature flags |
| `usb_descriptors.cpp` | Device + configuration + HID report descriptors, string descriptors |
| `usb_callbacks.cpp` | TinyUSB host-side callbacks (§3.5) |
| `hid_report.cpp` | `send_hid_scroll()` and friends (§5) |

### 3.4 Device descriptor

```
Manufacturer: "winDial"
Product:      "winDial Scroll Controller"
Serial:       MAC suffix (lowercase hex, no separators, e.g. "ef461c")
bMaxPower:    250  (= 500 mA; see §10 for rationale)
```

Serial uses the MAC suffix from `efuse_mac_get_default()` so each unit reports unique. Windows uses serial as part of HID identity for "remember device" behavior.

### 3.5 Required callbacks

```cpp
uint8_t const* tud_hid_descriptor_report_cb(uint8_t inst) {
    (void)inst; return hid_report_descriptor;
}

uint16_t tud_hid_get_report_cb(uint8_t inst, uint8_t rid,
                               hid_report_type_t type,
                               uint8_t* buf, uint16_t len) {
    (void)inst; (void)rid; (void)type; (void)buf; (void)len;
    return 0;
}

void tud_hid_set_report_cb(uint8_t inst, uint8_t rid,
                           hid_report_type_t type,
                           uint8_t const* buf, uint16_t len) {
    (void)inst; (void)rid; (void)type; (void)buf; (void)len;
}

void tud_hid_report_complete_cb(uint8_t inst,
                                uint8_t const* report, uint16_t len) {
    (void)inst; (void)report; (void)len;
}
```

`tud_hid_report_complete_cb` is the trap. Without it, `tud_hid_ready()` returns true exactly once — the first scroll works, then nothing. This is not in TinyUSB's "minimal" examples but is required for any HID stream beyond a single report.

---

## 4. HID Report Descriptor

Boot-compatible mouse with 3 buttons (unused), X, Y, Wheel. Buttons are included because Windows and most apps reject "wheel-only" mouse descriptors or map the wheel to wrong axes when no button block is present.

```c
static const uint8_t hid_report_descriptor[] = {
    0x05, 0x01,       // Usage Page (Generic Desktop)
    0x09, 0x02,       // Usage (Mouse)
    0xA1, 0x01,       // Collection (Application)
    0x85, 0x01,       //   Report ID (1)
    0x09, 0x01,       //   Usage (Pointer)
    0xA1, 0x00,       //   Collection (Physical)

    // Buttons 1-3 (3 bits) + 5 bits padding
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03,
    0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x03, 0x81, 0x02,
    0x75, 0x05, 0x95, 0x01, 0x81, 0x01,

    // X, Y, Wheel — three int8, relative
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38,
    0x15, 0x81, 0x25, 0x7F,
    0x75, 0x08, 0x95, 0x03, 0x81, 0x06,

    0xC0, 0xC0
};
```

**Report payload (4 bytes, ID prepended by TinyUSB):** `[buttons=0, x=0, y=0, wheel=±1]`.

X and Y are always 0 in Phase 1. They are present in the descriptor because parsers expect them; they are not used.

---

## 5. Encoder → HID Pipeline

### 5.1 Direction mapping

| Rotation | Channel that pulses | Wheel value | Effect |
|----------|---------------------|-------------|--------|
| CW | A (GPIO 8) | +1 | Scroll down |
| CCW | B (GPIO 7) | −1 | Scroll up |

A compile-time `INVERT_SCROLL` flag flips the mapping. No runtime configuration in Phase 1.

### 5.2 Driver (unchanged from v2 firmware)

`encoder.cpp`: `esp_timer` at 3 ms, `DEBOUNCE_TICKS=2` (6 ms effective). Maintains `enc_count` (atomic int32_t). Timer runs independently of the main loop so HID send, LVGL render, and I2C traffic do not cause missed detents.

Theoretical max throughput: ~166 detents/sec. Real-world fast spinning produces ~80–120 detents/sec. Adequate for Phase 1.

### 5.3 HID send

```cpp
void send_hid_scroll(int8_t direction) {
    // Bounded wait for endpoint readiness — drops only if host is genuinely stalled
    for (uint8_t r = 0; r < 10 && !tud_hid_ready(); r++) {
        delayMicroseconds(100);
    }
    if (!tud_hid_ready()) return;

    uint8_t report[4] = { 0x00, 0x00, 0x00, (uint8_t)direction };
    tud_hid_n_report(0, /*report_id=*/0x01, report, sizeof(report));
}
```

Notes:
- `tud_hid_n_report()` (not `tud_hid_report()`) is the correct API for raw byte-array reports with explicit report ID.
- Report buffer does **not** contain the report ID. TinyUSB prepends it.
- Worst-case 1 ms blocking wait; if a healthy host stalls longer than that, dropping the detent is preferred to blocking the loop.

### 5.4 Detent processing in main loop

```cpp
static int32_t last_enc = 0;
static uint32_t last_scroll_ms = 0;

void process_encoder() {
    int32_t cur = enc_count;
    int32_t delta = cur - last_enc;
    if (delta == 0) return;

    int8_t  dir   = (delta > 0) ? +1 : -1;
    uint8_t steps = (uint8_t) std::min<int32_t>(abs(delta), 32);  // cap burst

    for (uint8_t i = 0; i < steps; i++) {
        send_hid_scroll(dir);
        on_scroll_detent();   // haptic, throttled internally
    }

    display_scroll_active(dir, steps);
    last_scroll_ms = millis();
    last_enc       = cur;
}
```

The 32-detent burst cap prevents runaway loops if the encoder accumulates a large delta during a long-blocked frame (e.g. WiFi DNS retry). Excess detents are dropped on the floor; this is preferable to several hundred milliseconds of blocking HID writes.

---

## 6. Display — Three States

### 6.1 Layout

```
SCROLL ACTIVE         IDLE
+----------------+    +----------------+
|                |    |                |
|       V        |    |     14:32      |
|                |    |                |
|     ----       |    |    winDial     |
|                |    |                |
+----------------+    +----------------+
```

Dark background, white/light-grey foreground. No color in Phase 1 (color comes with screen-class differentiation in Phase 2).

### 6.2 State machine

| State | Entry | Exit | Render rate |
|-------|-------|------|-------------|
| Active | Detent processed | 0 ms after | 30 Hz max during state |
| Recently active | Last detent + 0 ms | Last detent + 2000 ms | 30 Hz, opacity ramps to 0 |
| Idle | 2000 ms since last detent | Next detent | 1 Hz |

Transition idle → active is instant: no fade, no screen rebuild, just swap the rendered group.

### 6.3 Manual animation (mandatory)

LVGL's `lv_anim_*` API is broken on this hardware. All visual change is computed per frame from `millis()`:

```cpp
struct ArrowAnim { uint32_t bounce_start; float scale; uint8_t opacity; };
static ArrowAnim arrow;

void update_arrow_frame() {
    uint32_t t = millis() - arrow.bounce_start;
    if (t < 75)        arrow.scale = 1.0f + 0.15f * (t / 75.0f);
    else if (t < 150)  arrow.scale = 1.15f - 0.15f * ((t - 75) / 75.0f);
    else               arrow.scale = 1.0f;
}
```

Same pattern for the intensity bar (length proportional to detents/sec over a 200 ms window) and the recently-active opacity ramp (linear, 100→0 over 2000 ms).

### 6.4 Render discipline

Per TECH_REF §1 lesson #3 — violating any of these makes the device feel broken even when it works:

- `lv_refr_now()` only on state changes (active enter, idle enter, clock minute tick).
- Active state still redraws only when `arrow.scale` or `bar.length` actually changes by >1 px.
- `lv_timer_handler()` every loop iteration (LVGL internal timers).
- Full screen rebuild (`rebuild_screen`) **only** on state transition. Every static `lv_obj_t*` for the destroyed screen must be nulled in the same statement (TECH_REF §1 lesson #5).

### 6.5 Idle clock

NTP via `wifi_manager` + `ntp_time` modules from v2 firmware, unchanged. Time displayed in 24h format, Europe/Oslo. If WiFi is unavailable at boot, idle screen shows `--:--` with "winDial" — never blank.

---

## 7. Haptic

DRV2605L, LRA mode, library 6, effect 3 (Strong Click 30%) per detent.

```cpp
void on_scroll_detent() {
    static uint32_t last_ms = 0;
    uint32_t now = millis();
    if (now - last_ms < 20) return;     // 50 Hz cap (TECH_REF §4)
    last_ms = now;
    haptic_play(3);
}
```

Each `haptic_play()` is 4 I2C writes (stop, seq, end, go). Touch is not read in Phase 1, so there is no I2C contention. If touch is re-introduced in Phase 2, the cooldown discipline from TECH_REF §4 must come back.

**Expected behavior:** at slow rotation, a click per detent. At fast rotation (>50 detents/sec), clicks merge into a continuous low buzz. This is intentional, not a bug — the alternative (queuing every detent) overloads the LRA driver.

---

## 8. Main Loop & Timing Budget

```cpp
void loop() {
    tud_task();              //  1. TinyUSB device events — never skip
    wifi_check();            //  2. reconnect if dropped
    process_encoder();       //  3. HID send + haptic + display state
    display_update_state();  //  4. timeouts: active → recent → idle
    display_render();        //  5. lv_refr_now() if dirty AND ≥33 ms since last
    lv_timer_handler();      //  6. LVGL internal tick
}
```

### Per-iteration budget (target: ≤5 ms steady state)

| Step | Typical | Worst case |
|------|---------|------------|
| `tud_task()` | <0.1 ms | ~1 ms during enumeration |
| `wifi_check()` | <0.05 ms | reconnect attempts deferred |
| `process_encoder()` (no detent) | <0.01 ms | — |
| `process_encoder()` (1 detent) | ~0.3 ms | ~1.3 ms (HID retry max) |
| `display_render()` (no change) | 0 ms | — |
| `display_render()` (state change) | ~3 ms | ~5 ms |
| `lv_timer_handler()` | <0.5 ms | ~1 ms |

Anything that pushes a steady-state iteration above ~10 ms should be moved to a timer or rejected. WiFi HTTP, weather fetch, and similar long operations are out of Phase 1 scope.

### Init order

```
display_init()  → SPI bus, LVGL, Waveshare panel sequence
encoder_init()  → GPIO config, esp_timer 3 ms start
i2c_init()      → Wire.begin(11, 12)            // shared, see below
haptic_init()   → DRV2605 probe + LRA + library 6
usb_init()      → TinyUSB descriptors + start
wifi_init()     → non-blocking
ntp_init()      → configTzTime("CET-1CEST,M3.5.0/2,M10.5.0/3", ...)
```

`i2c_init()` is a new helper that calls `Wire.begin(11, 12)` once. `touch_init()` is **not** called in Phase 1; the I2C init it used to perform is now its own function. This removes the latent footgun where any future touch re-introduction would silently re-call `Wire.begin()` (TECH_REF §6 init order, decoupled).

---

## 9. Test Procedure

Pass criteria are stated for each test. Failures are bugs, not "intermittent."

| # | Test | Expected | Measurement |
|---|------|----------|-------------|
| 1 | Plug in, fresh Win 10 + Win 11 | "winDial Scroll Controller" under HID, no driver dialogs | Device Manager screenshot per OS |
| 2 | CW rotation, slow (1 detent/sec, 20 detents) | 20 scroll-down events | Visible in Chrome scroll counter test page |
| 3 | CCW rotation, slow (20 detents) | 20 scroll-up events | Same |
| 4 | Fast rotation, 100 detents in <5 sec | ≥95 scroll events | Chrome scroll counter |
| 5 | Slow then fast then slow | No direction inversion or stuck states | Visual |
| 6 | Display — active state | Arrow + bar visible during rotation, correct direction | Visual |
| 7 | Display — bounce | Scale animation visible per detent at slow speed | Visual at <2 detents/sec |
| 8 | Display — idle entry | Clock shown 2±0.2 s after last detent | Stopwatch |
| 9 | Display — instant wake | First detent scrolls *and* updates display in <50 ms | Subjective; high-speed video if disputed |
| 10 | Haptic at slow speed | Distinct click per detent | Felt |
| 11 | Haptic at fast speed | Merged buzz, no driver fault | Felt; check serial for I2C errors |
| 12 | Replug × 5 | All 5 reconnects succeed, no crashes | Device Manager + scroll test |
| 13 | USB-C orientation flip | Other side enumerates as CH340 (COM7); flip back works | Tester instruction |
| 14 | 10-min stability | Mixed scroll + idle, no crash, no display freeze | Free-form session |
| 15 | Power-glitch host (USB hub w/ several devices) | Either works correctly OR fails to enumerate cleanly (no half-state) | Connect to known-weak hub |
| 16 | NTP unavailable at boot | Idle shows `--:--`, scroll still works | Disconnect WiFi before boot |

Tests 1–14 are blocking. Tests 15–16 are documenting behavior, not gating release.

---

## 10. Risks and Open Decisions

### 10.1 Encoder direction reliability
The bidirectional-switch design provides no quadrature redundancy. A single mechanical bounce that fires the wrong channel becomes a wrong-direction detent. The 6 ms debounce mitigates short bounces but cannot recover from a clean-but-wrong pulse. **Mitigation in Phase 1:** none beyond what the existing driver provides. **Action:** during stability test (#14), keep a counter of direction reversals < 100 ms apart. If >0.5% of detents, escalate to a hardware investigation.

### 10.2 USB power
`bMaxPower=250` (500 mA) is the USB 2.0 ceiling. ESP32-S3 + WiFi + display + haptic peak around 350 mA; healthy hosts comply. Weak hubs and some laptop ports under load do not. **Decision required:** Phase 2 should evaluate whether NTP can be one-shot at boot then WiFi off, dropping peak draw by ~250 mA. Phase 1 keeps WiFi on for visible idle clock accuracy.

### 10.3 USB-C orientation duality
Cable orientation selects between ESP32-S3 (HID-capable) and CH340 (UART-only) chips. Acceptable for engineering and pre-production. **Not acceptable for shipping product.** Hardware revision required before public release. Phase 1 ships with a tester-facing note.

### 10.4 Display latency on idle → active
"Instant" is asserted; LVGL screen swap on this hardware can run 30–60 ms cold. Risk: first detent after a long idle feels delayed. **Mitigation:** keep the active-state objects allocated in PSRAM and toggle visibility instead of `rebuild_screen()` on the active↔idle boundary. Verify with test #9.

### 10.5 LVGL animation API regression
The `lv_anim_*` API is currently broken; manual animation works around it. If a future LVGL upgrade fixes it, simplification is possible but not required. Document `update_arrow_frame()` as the authoritative animation pattern for this codebase.

### 10.6 HID boot protocol
Not implemented. Pre-boot environments (BIOS, GRUB, recovery) won't see the device. Out of Phase 1 scope. Add to Phase 2 if user research surfaces a use case.

### 10.7 Font / branding
"winDial" is ASCII-safe with the bundled Montserrat. If marketing later wants Norwegian or extended Latin in display strings, a custom font build is required (TECH_REF §1).

---

## 11. Build, Flash, Debug

```bash
pio run -e knob

python -m esptool --chip esp32s3 --port COM9 --baud 460800 \
  --before default-reset --after hard-reset \
  write-flash -z --flash-mode dio --flash-freq 80m --flash-size 16MB \
  0x10000 .pio/build/knob/firmware.bin
```

**Serial debugging:** With `ARDUINO_USB_MODE=0`, USB CDC is off. Two options:
1. Flip the USB-C cable to engage the CH340 side (COM7) — only useful for boot logs, not live debugging while HID is in use.
2. Add UDP log shipping: a `log_udp.cpp` that broadcasts on port 8888 and a host-side listener. Recommended for Phase 1 development; small footprint, no descriptor complexity.

CDC-as-second-TinyUSB-interface is rejected for Phase 1: it makes the descriptor composite, which is what we explicitly deferred.

---

## 12. End State

Plug into Windows. Device appears as "winDial Scroll Controller" without prompts. Rotate clockwise — page scrolls down. Rotate counter-clockwise — page scrolls up. The display shows an arrow in the scroll direction with a bounce per detent and a bar that grows with speed. Stop rotating — two seconds later the arrow fades to a clock. Each detent is a click in the aluminum housing. Replug — works. No installer. No driver. No settings.

Anything not in this list is out of scope for Phase 1.
