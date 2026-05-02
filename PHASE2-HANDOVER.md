# winDial — Phase 2 Handover

## Phase 1 Status: SHIPPED

Phase 1 delivered a zero-driver USB HID scroll controller. Tested on Windows 10/11 and macOS. All six Phase 1 requirements pass:

| # | Requirement | Result |
|---|-------------|--------|
| 1 | Enumerates as HID without driver install | "winDial Scroll Controller" appears in Device Manager / System Report |
| 2 | CW = scroll down, CCW = scroll up | Works in Chrome, VSCode, File Explorer, Finder |
| 3 | 1 detent = 1 scroll line | Verified |
| 4 | Display never blank | Idle clock or scroll arrow always visible |
| 5 | Reconnect cleanly across replug | Verified |
| 6 | Survives extended mixed use | No crashes observed |

---

## What Exists Now

### Architecture

```
USB-C → ESP32-S3 USB-OTG → Arduino TinyUSB → USBHIDMouse
                  ↕
         Encoder (GPIO 8/7, 2ms timer)
                  ↓
         process_encoder() → Mouse.move(0, 0, ±1)
                           → haptic click (50Hz cap)
                           → display_scroll_active()
                  ↓
         Display (LVGL 9.2, 360x360 ST77916 QSPI)
           ACTIVE: arrow + speed bar, fading over 2s
           IDLE: clock (NTP) + "winDial" branding
```

### File Map

| File | Responsibility | Phase 2 Impact |
|------|---------------|----------------|
| `platformio.ini` | Build config, TinyUSB via `ARDUINO_USB_MODE=0` | Add new USB classes if composite |
| `src/main.cpp` | Init order, main loop, encoder→HID pipeline | Touch re-integration, new HID modes |
| `src/hid_report.cpp` | `USBHIDMouse` wrapper — `usb_init()`, `send_hid_scroll()` | Replace with composite HID |
| `include/hid_report.h` | Public API: `usb_init()`, `send_hid_scroll()` | Expand API for new report types |
| `src/display.cpp` | QSPI driver (unchanged) + two-state scroll/idle display | Add screen classes, touch nav |
| `src/display.h` | 6-function Phase 1 API | Expand for new screens |
| `src/encoder.cpp/.h` | Timer-polled bidi switch, `enc_count` | Unchanged — solid |
| `src/haptic.cpp/.h` | DRV2605L LRA driver | Add I2C contention handling if touch returns |
| `src/i2c_bus.cpp/.h` | `Wire.begin(11, 12)` — decoupled from touch | May absorb touch reset logic |
| `src/wifi_manager.cpp/.h` | WiFi STA, 5s reconnect | Consider one-shot-then-off for power |
| `src/ntp_time.cpp/.h` | NTP, Europe/Oslo, 24h format | Unchanged |
| `src/touch.cpp/.h` | **Compiled but NOT called** | Re-integrate for Phase 2 |
| `src/weather.cpp/.h` | **Compiled but NOT called** | Re-integrate if weather screen returns |
| `include/board_pins.h` | All GPIO assignments | Unchanged |
| `include/secrets.h` | WiFi SSID/pass, coords, TZ | Gitignored |

### Critical Implementation Details

**USB stack — DO NOT use raw TinyUSB.**
The ESP32-S3 Arduino core (2.0.14) requires `USB.begin()` to switch the PHY from USB-Serial-JTAG to USB-OTG. Raw `tusb_init()` does not perform this switch. All USB work must use the Arduino USB library (`USB.h`, `USBHID.h`, `USBHIDMouse.h`, etc.).

`build_unflags = -DARDUINO_USB_MODE=1` is required in `platformio.ini` — without it, the board definition's default overrides our `ARDUINO_USB_MODE=0`.

**Display — no `lv_anim_*`, no `rebuild_screen()` on hot transitions.**
LVGL animations don't render on this hardware. All visual change is driven manually from the loop via `millis()`. Screen transitions between active/idle use `LV_OBJ_FLAG_HIDDEN` visibility toggle (not `lv_obj_del` + rebuild) to avoid 30-60ms stalls.

**I2C bus sharing — touch and haptic contention.**
Touch (CST816T, 0x15) and haptic (DRV2605L, 0x5A) share the I2C bus on GPIO 11/12. Phase 1 avoids contention by not calling `touch_init()`. When touch returns in Phase 2, the 300ms haptic cooldown from TECH_REF §4 must be restored. Each `haptic_play()` is 4 I2C writes that can disrupt touch reads.

**Encoder — not quadrature.**
Bidirectional switch: CW pulses channel A (GPIO 8), CCW pulses channel B (GPIO 7). No phase relationship. The timer-polled driver is proven and should not be modified.

**Flashing with `ARDUINO_USB_MODE=0`.**
After flashing, the device no longer presents a COM port. COM9 disappears. To reflash, you must have the cable oriented for the ESP32-S3 side BEFORE flashing, or use the ROM bootloader (hold BOOT + reset). The CH340 side (COM7) connects to a different chip and cannot program the ESP32-S3.

---

## Phase 2 Scope (from FSD Phase 1 non-goals)

### Confirmed Phase 2 Features

1. **Composite HID** — Mouse + Consumer Control + Surface Dial
   - Volume up/down, play/pause, mute via Consumer Control
   - Windows Surface Dial protocol for radial menu integration
   - Vendor-specific interface for configuration app (stretch)

2. **Touch input** — Re-enable CST816T
   - Tap to switch modes (scroll / volume / dial)
   - Long-press for settings
   - Restore I2C contention handling with haptic

3. **Multiple screen classes** — Different display per mode
   - Scroll mode: current arrow + bar (keep)
   - Volume mode: arc/ring visualization
   - Dial mode: radial indicator
   - Idle: clock (keep)

4. **Acceleration curves** — Speed-dependent scroll multiplier
   - Slow: 1 detent = 1 line (current)
   - Medium: 1 detent = 3 lines
   - Fast: 1 detent = 1 page

### Deferred / Evaluate

- **BLE** — Wireless HID. Requires power management strategy.
- **Audio** — PCM5100A DAC + MEMS mic. No use case identified yet.
- **Secondary ESP32** — BT/audio chip. No communication protocol designed.
- **Norwegian characters** — Requires custom Montserrat font build.
- **HID boot protocol** — BIOS/GRUB support. Add if user research shows need.
- **WiFi one-shot-then-off** — Drop peak power from ~350mA to ~100mA. Evaluate for battery/weak-hub scenarios.

### Hardware Risk

**USB-C orientation duality** (FSD §10.3): Cable orientation selects ESP32-S3 vs CH340 chip. Acceptable for development, not for shipping. Hardware revision required before public release.

---

## Recommended Phase 2 Starting Point

1. Write FSD Phase 2 focusing on composite HID + touch mode switching
2. Prototype the Arduino composite HID (`USBHID` + `USBHIDConsumerControl` + custom dial report) — verify Windows/Mac enumeration before writing display code
3. Re-integrate `touch_init()` into `i2c_init()` or create `touch_begin()` that uses the existing Wire instance
4. Design the mode state machine (scroll / volume / dial) before implementing screens

---

## Resources

| Document | Location |
|----------|----------|
| Phase 1 FSD | `FSD-Phase1-USB-HID-Scroll-v3.md` |
| Technical Reference | `HANDOVER.md` (covers all hardware interfaces) |
| Phase 1 Implementation Plan | `docs/superpowers/plans/2026-05-02-usb-hid-scroll-phase1.md` |
| Arduino USB Library Source | `~/.platformio/packages/framework-arduinoespressif32/libraries/USB/src/` |
| IDF TinyUSB Config | `~/.platformio/packages/framework-arduinoespressif32/tools/sdk/esp32s3/sdkconfig` |
