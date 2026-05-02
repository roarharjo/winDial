# winDial Phase 1: USB HID Scroll — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Transform the existing Waveshare ESP32-S3 knob firmware into a zero-driver USB HID scroll controller with visual feedback and haptic clicks.

**Architecture:** Replace the multi-screen touch-driven application with a single-purpose HID mouse device. The encoder drives scroll events over USB HID, the display shows directional feedback while scrolling and a clock while idle, and the haptic motor clicks per detent. Touch, weather, and multi-screen navigation are removed from the loop (source stays compiled but uncalled).

**Tech Stack:** ESP32-S3 Arduino (espressif32@6.6.0), TinyUSB HID, LVGL 9.2, DRV2605L haptic, timer-polled bidirectional encoder.

**Source project:** `C:\Users\roarh\code\waveshare_knob\`
**FSD reference:** `C:\Users\roarh\Documents\code\winDail\FSD-Phase1-USB-HID-Scroll-v3.md`

**Git:** Handled manually by the user — no commit steps in this plan.

---

## File Structure

| Action | File | Responsibility |
|--------|------|---------------|
| Modify | `platformio.ini` | Add TinyUSB build flags, disable CDC |
| Create | `include/usb_descriptors.h` | Extern declarations for descriptor arrays |
| Create | `src/usb_descriptors.cpp` | Device, config, HID report, string descriptors + callbacks |
| Create | `src/usb_callbacks.cpp` | TinyUSB HID class callbacks |
| Create | `include/hid_report.h` | `send_hid_scroll()`, `usb_init()` declarations |
| Create | `src/hid_report.cpp` | HID report send logic, USB initialization |
| Create | `include/i2c_bus.h` | `i2c_init()` declaration |
| Create | `src/i2c_bus.cpp` | I2C bus initialization (decoupled from touch_init) |
| Rewrite | `src/display.h` | Simplified Phase 1 display API |
| Rewrite | `src/display.cpp` | Three-state scroll/idle display (keep QSPI driver) |
| Rewrite | `src/main.cpp` | Phase 1 main loop |
| Unchanged | `src/encoder.cpp`, `src/encoder.h` | Timer-polled bidi switch driver |
| Unchanged | `src/haptic.cpp`, `src/haptic.h` | DRV2605 LRA driver |
| Unchanged | `src/wifi_manager.cpp/.h` | WiFi STA connectivity |
| Unchanged | `src/ntp_time.cpp/.h` | NTP time sync (Europe/Oslo) |
| Unchanged | `src/touch.cpp/.h` | Compiled, not called in Phase 1 |
| Unchanged | `src/weather.cpp/.h` | Compiled, not called in Phase 1 |
| Unchanged | `include/board_pins.h` | Pin definitions |
| Unchanged | `include/secrets.h` | WiFi credentials, TZ string |

---

## Task 1: Build Configuration

**Files:**
- Modify: `platformio.ini`

- [ ] **Step 1: Update platformio.ini build flags**

Replace the build_flags section. Changes: `ARDUINO_USB_MODE=0` (TinyUSB), `ARDUINO_USB_CDC_ON_BOOT=0` (no serial-over-USB), `CFG_TUD_HID=1` (enable HID class), `CFG_TUD_HID_EP_BUFSIZE=16`.

```ini
[env:knob]
platform = espressif32@6.6.0
board = esp32-s3-devkitc-1
framework = arduino
board_build.flash_mode = qio
board_build.flash_size = 16MB
board_build.psram_type = opi
board_build.arduino.memory_type = qio_opi
board_upload.flash_size = 16MB
board_upload.maximum_size = 16777216
upload_port = COM9
monitor_port = COM7
monitor_speed = 115200
build_flags =
  -D BOARD_HAS_PSRAM
  -D ARDUINO_USB_MODE=0
  -D ARDUINO_USB_CDC_ON_BOOT=0
  -D CFG_TUD_HID=1
  -D CFG_TUD_HID_EP_BUFSIZE=16
  -D LV_CONF_SKIP=1
  -D LV_COLOR_DEPTH=16
  -D LV_COLOR_16_SWAP=1
  -D LV_TICK_CUSTOM=1
  -D "LV_TICK_CUSTOM_INCLUDE=\"Arduino.h\""
  -D "LV_TICK_CUSTOM_SYS_TIME_EXPR=(millis())"
  -D LV_FONT_MONTSERRAT_14=1
  -D LV_FONT_MONTSERRAT_24=1
  -D LV_FONT_MONTSERRAT_48=1
  -D LV_USE_LOG=0
  -D LV_USE_SYSMON=0
  -D LV_USE_PERF_MONITOR=0
  -D LV_USE_MEM_MONITOR=0
  -D LV_USE_OBSERVER=1
  -D LV_USE_ASSERT_NULL=0
  -D LV_USE_ASSERT_MALLOC=0
  -D LV_USE_ASSERT_OBJ=0
  -D LV_USE_ASSERT_STYLE=0
  ; -D INVERT_SCROLL
lib_deps =
  lvgl/lvgl@~9.2.0
  bblanchon/ArduinoJson@^7
```

Notes:
- `monitor_port` changed to COM7 (CH340 side) since USB CDC is disabled on the HID side.
- `INVERT_SCROLL` is commented out. Uncomment to flip scroll direction.

- [ ] **Step 2: Compile to verify flags are accepted**

Run: `cd /c/Users/roarh/code/waveshare_knob && pio run -e knob`

Expected: Compilation will fail with missing includes/symbols — this is expected at this stage. The build should get past the flag parsing and into C++ compilation. If it fails on unknown flags, the TinyUSB integration needs adjustment (see Troubleshooting below).

**Troubleshooting — TinyUSB integration:**
If `CFG_TUD_HID` is not recognized or TinyUSB headers are not found, the ESP32 Arduino core may handle TinyUSB differently. Fallback: add `Adafruit TinyUSB Library` to lib_deps and adjust includes.

---

## Task 2: USB Descriptors

**Files:**
- Create: `include/usb_descriptors.h`
- Create: `src/usb_descriptors.cpp`

- [ ] **Step 1: Create usb_descriptors.h**

```cpp
#pragma once
#include <stdint.h>

extern const uint8_t hid_report_descriptor[];
extern const size_t  hid_report_descriptor_len;

// Compute serial string from ESP32 MAC — call before USB init
void usb_serial_init();
```

- [ ] **Step 2: Create usb_descriptors.cpp**

```cpp
#include "usb_descriptors.h"
#include "tusb.h"
#include "esp_mac.h"
#include <string.h>
#include <stdio.h>

// ============ HID REPORT DESCRIPTOR (FSD §4) ============
// Boot-compatible mouse: 3 buttons (unused) + X, Y, Wheel (int8 relative)
// Buttons included because Windows rejects wheel-only mouse descriptors.

const uint8_t hid_report_descriptor[] = {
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

const size_t hid_report_descriptor_len = sizeof(hid_report_descriptor);

// ============ DEVICE DESCRIPTOR ============

static const tusb_desc_device_t desc_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    .bDeviceClass       = 0x00,
    .bDeviceSubClass    = 0x00,
    .bDeviceProtocol    = 0x00,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = 0x303A,    // Espressif VID
    .idProduct          = 0x8141,    // winDial Phase 1
    .bcdDevice          = 0x0100,
    .iManufacturer      = 1,
    .iProduct           = 2,
    .iSerialNumber      = 3,
    .bNumConfigurations = 1,
};

// ============ CONFIGURATION DESCRIPTOR ============

#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN)

static const uint8_t desc_configuration[] = {
    // Config: 1 interface, bus-powered, 500 mA
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, CONFIG_TOTAL_LEN, 0, 500),
    // HID: interface 0, no boot protocol, EP 0x81 IN, 1 ms poll
    TUD_HID_DESCRIPTOR(0, 0, HID_ITF_PROTOCOL_NONE,
                       sizeof(hid_report_descriptor), 0x81,
                       CFG_TUD_HID_EP_BUFSIZE, 1),
};

// ============ STRING DESCRIPTORS ============

static char serial_str[7] = "000000";

static const char* string_desc_arr[] = {
    (const char[]){0x09, 0x04},    // 0: Language (English US)
    "winDial",                      // 1: Manufacturer
    "winDial Scroll Controller",    // 2: Product
    serial_str,                     // 3: Serial (MAC suffix)
};

#define STRING_DESC_COUNT (sizeof(string_desc_arr) / sizeof(string_desc_arr[0]))

void usb_serial_init() {
    uint8_t mac[6];
    esp_efuse_mac_get_default(mac);
    snprintf(serial_str, sizeof(serial_str), "%02x%02x%02x",
             mac[3], mac[4], mac[5]);
}

// ============ TINYUSB DESCRIPTOR CALLBACKS ============
// These override the framework's weak defaults.

extern "C" {

uint8_t const* tud_descriptor_device_cb(void) {
    return (uint8_t const*)&desc_device;
}

uint8_t const* tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return desc_configuration;
}

static uint16_t _desc_str_buf[33];

uint16_t const* tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    uint8_t chr_count;

    switch (index) {
        case 0:
            _desc_str_buf[1] = 0x0409;  // English (US)
            chr_count = 1;
            break;
        default:
            if (index >= STRING_DESC_COUNT) return NULL;
            const char* str = string_desc_arr[index];
            chr_count = (uint8_t)strlen(str);
            if (chr_count > 31) chr_count = 31;
            for (uint8_t i = 0; i < chr_count; i++) {
                _desc_str_buf[1 + i] = str[i];
            }
            break;
    }

    _desc_str_buf[0] = (uint16_t)((TUSB_DESC_STRING << 8) |
                                   (2 * chr_count + 2));
    return _desc_str_buf;
}

} // extern "C"
```

**Key decisions in this file:**
- `extern "C"` wraps callbacks — TinyUSB declares them as C symbols.
- VID 0x303A (Espressif), PID 0x8141 (arbitrary development PID).
- `HID_ITF_PROTOCOL_NONE` — boot protocol not implemented (FSD §10.6).
- Serial from last 3 bytes of MAC, lowercase hex, no separators.

- [ ] **Step 3: Compile to check descriptor code**

Run: `cd /c/Users/roarh/code/waveshare_knob && pio run -e knob 2>&1 | head -50`

Expected: May still fail (missing callbacks / main), but `usb_descriptors.cpp` should compile without errors. If `tusb.h` is not found, check that `ARDUINO_USB_MODE=0` is active.

---

## Task 3: USB Callbacks

**Files:**
- Create: `src/usb_callbacks.cpp`

- [ ] **Step 1: Create usb_callbacks.cpp**

All four callbacks required by TinyUSB's HID class driver. `tud_hid_report_complete_cb` is the critical one — without it, `tud_hid_ready()` returns true only once and all subsequent HID reports silently fail (FSD §3.5).

```cpp
#include "tusb.h"
#include "usb_descriptors.h"

extern "C" {

// Called by TinyUSB to get the HID report descriptor for this instance.
uint8_t const* tud_hid_descriptor_report_cb(uint8_t instance) {
    (void)instance;
    return hid_report_descriptor;
}

// Called when host requests a report via GET_REPORT control transfer.
// Phase 1 does not support this — return 0 (no data).
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                               hid_report_type_t type,
                               uint8_t* buffer, uint16_t reqlen) {
    (void)instance; (void)report_id; (void)type;
    (void)buffer; (void)reqlen;
    return 0;
}

// Called when host sends a report via SET_REPORT control transfer.
// Phase 1 does not handle incoming reports.
void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                           hid_report_type_t type,
                           uint8_t const* buffer, uint16_t bufsize) {
    (void)instance; (void)report_id; (void)type;
    (void)buffer; (void)bufsize;
}

// Called when an IN report transfer completes (host ACKed our report).
// CRITICAL: without this, tud_hid_ready() returns true exactly once.
void tud_hid_report_complete_cb(uint8_t instance,
                                uint8_t const* report, uint16_t len) {
    (void)instance; (void)report; (void)len;
}

} // extern "C"
```

---

## Task 4: HID Report Sender

**Files:**
- Create: `include/hid_report.h`
- Create: `src/hid_report.cpp`

- [ ] **Step 1: Create hid_report.h**

```cpp
#pragma once
#include <stdint.h>

void usb_init();
void send_hid_scroll(int8_t direction);
```

- [ ] **Step 2: Create hid_report.cpp**

```cpp
#include "hid_report.h"
#include "usb_descriptors.h"
#include "tusb.h"
#include <Arduino.h>

void usb_init() {
    usb_serial_init();

    // ESP32-S3 Arduino with ARDUINO_USB_MODE=0 may auto-init TinyUSB.
    // Call tusb_init() only if not already done.
    if (!tusb_inited()) {
        tusb_init();
    }

    Serial.println("[USB ] TinyUSB HID initialized");
}

// Send a single scroll report: direction = +1 (down) or -1 (up).
// Report: [buttons=0, x=0, y=0, wheel=direction], report ID 0x01.
// Bounded wait for endpoint readiness — drops if host is stalled >1 ms.
void send_hid_scroll(int8_t direction) {
    for (uint8_t r = 0; r < 10 && !tud_hid_ready(); r++) {
        delayMicroseconds(100);
    }
    if (!tud_hid_ready()) return;

    uint8_t report[4] = { 0x00, 0x00, 0x00, (uint8_t)direction };
    tud_hid_n_report(0, 0x01, report, sizeof(report));
}
```

- [ ] **Step 3: Compile USB stack**

Run: `cd /c/Users/roarh/code/waveshare_knob && pio run -e knob 2>&1 | tail -20`

Expected: USB source files compile. Remaining errors should be from main.cpp (still the old version). If you get "multiple definition" errors for descriptor callbacks, the Arduino core provides strong (not weak) implementations — see Troubleshooting at end of plan.

---

## Task 5: I2C Bus Init

**Files:**
- Create: `include/i2c_bus.h`
- Create: `src/i2c_bus.cpp`

- [ ] **Step 1: Create i2c_bus.h**

```cpp
#pragma once

void i2c_init();
```

- [ ] **Step 2: Create i2c_bus.cpp**

Decouples I2C bus initialization from `touch_init()`. In v2 firmware, `Wire.begin(11, 12)` lived inside `touch_init()`. Phase 1 doesn't call `touch_init()` but still needs the bus for haptic.

```cpp
#include "i2c_bus.h"
#include "board_pins.h"
#include <Wire.h>
#include <Arduino.h>

void i2c_init() {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setClock(400000);
    Serial.println("[I2C ] Bus ready (SDA=11, SCL=12, 400kHz)");
}
```

---

## Task 6: Display Rewrite

**Files:**
- Rewrite: `src/display.h`
- Rewrite: `src/display.cpp` (keep QSPI driver, replace screen logic)

This is the largest task. The display changes from 5 multi-screen layouts to a two-state scroll/idle display. The entire QSPI driver and LVGL init infrastructure is retained unchanged.

- [ ] **Step 1: Replace display.h**

```cpp
#pragma once

void display_init();
void display_build_screen();
void display_scroll_active(int8_t dir, uint8_t steps);
void display_update_state();
void display_render();
void display_set_brightness(uint8_t level);
```

- [ ] **Step 2: Edit display.cpp — keep QSPI driver, replace screen logic**

The existing `display.cpp` has two sections:
1. **Lines 1–233:** QSPI SPI driver, panel init, LVGL flush callback, `display_init()`. **Keep all of this unchanged.**
2. **Lines 234–end:** Screen enum, `rebuild_screen()`, all `display_draw_*` functions, `display_flush()`. **Delete all of this.**

Add the following `#include` to the top of the file (after the existing includes):

```cpp
#include "ntp_time.h"
```

Then append the following code after the closing brace of `display_init()`:

```cpp
// ============ PHASE 1: SCROLL/IDLE DISPLAY ============
// Two states: ACTIVE (arrow + speed bar, fading to 0 over 2s) and IDLE (clock).
// All LVGL objects created once, visibility toggled — no rebuild_screen() on
// state transitions (FSD §10.4: avoids 30-60ms cold swap).

enum DisplayState { DISP_ACTIVE, DISP_IDLE };

static DisplayState disp_state  = DISP_IDLE;
static uint32_t last_scroll_ms  = 0;
static uint32_t last_render_ms  = 0;
static bool     render_dirty    = true;

// --- LVGL objects (created once, visibility toggled) ---
static lv_obj_t *scr         = NULL;
static lv_obj_t *arrow_label = NULL;   // active group
static lv_obj_t *bar_obj     = NULL;   // active group
static lv_obj_t *time_label  = NULL;   // idle group
static lv_obj_t *brand_label = NULL;   // idle group

// --- Arrow bounce state ---
static struct {
    uint32_t bounce_start;
    int8_t   direction;      // +1 = down, -1 = up
    int16_t  base_y;         // rest Y position
} arrow_state = {0, 1, 0};

// --- Speed measurement (ring buffer of detent timestamps) ---
#define SPEED_WINDOW_MS   200
#define DETENT_LOG_SIZE   32

static uint32_t detent_log[DETENT_LOG_SIZE];
static uint8_t  detent_log_head = 0;

static void log_detent() {
    detent_log[detent_log_head] = millis();
    detent_log_head = (detent_log_head + 1) % DETENT_LOG_SIZE;
}

static uint16_t calc_bar_width() {
    uint32_t now = millis();
    uint8_t count = 0;
    for (int i = 0; i < DETENT_LOG_SIZE; i++) {
        if (detent_log[i] != 0 && now - detent_log[i] <= SPEED_WINDOW_MS)
            count++;
    }
    uint16_t w = count * 10;        // ~10px per detent in window
    return (w > 200) ? 200 : w;     // cap at 200px
}

// --- Group visibility ---
static void show_active_group() {
    lv_obj_clear_flag(arrow_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(bar_obj, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(time_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(brand_label, LV_OBJ_FLAG_HIDDEN);
}

static void show_idle_group() {
    lv_obj_add_flag(arrow_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(bar_obj, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(time_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(brand_label, LV_OBJ_FLAG_HIDDEN);
}

// --- Arrow bounce animation (position-based, FSD §6.3) ---
static void update_arrow_bounce() {
    if (disp_state == DISP_IDLE) return;

    uint32_t t = millis() - arrow_state.bounce_start;
    int16_t offset = 0;

    if (t < 75)
        offset = (int16_t)(8.0f * (t / 75.0f));
    else if (t < 150)
        offset = (int16_t)(8.0f - 8.0f * ((t - 75) / 75.0f));

    // Move arrow in the scroll direction
    int16_t y = arrow_state.base_y +
                (arrow_state.direction > 0 ? offset : -offset);
    lv_obj_set_y(arrow_label, y);
}

// --- Public API ---

void display_build_screen() {
    scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    // ---- Active group ----
    arrow_label = lv_label_create(scr);
    lv_obj_set_style_text_font(arrow_label, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(arrow_label, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_align(arrow_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(arrow_label, 360);
    lv_obj_align(arrow_label, LV_ALIGN_CENTER, 0, -30);
    lv_label_set_text(arrow_label, "v");

    // Force layout so we can read back the computed Y
    lv_obj_update_layout(scr);
    arrow_state.base_y = lv_obj_get_y(arrow_label);

    bar_obj = lv_obj_create(scr);
    lv_obj_set_size(bar_obj, 40, 4);
    lv_obj_set_style_bg_color(bar_obj, lv_color_hex(0xAAAAAA), 0);
    lv_obj_set_style_bg_opa(bar_obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bar_obj, 0, 0);
    lv_obj_set_style_radius(bar_obj, 2, 0);
    lv_obj_align(bar_obj, LV_ALIGN_CENTER, 0, 30);

    // ---- Idle group ----
    time_label = lv_label_create(scr);
    lv_obj_set_style_text_font(time_label, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(time_label, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_align(time_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(time_label, 360);
    lv_obj_align(time_label, LV_ALIGN_CENTER, 0, -20);
    lv_label_set_text(time_label, "--:--");

    brand_label = lv_label_create(scr);
    lv_obj_set_style_text_font(brand_label, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(brand_label, lv_color_hex(0x808080), 0);
    lv_obj_set_style_text_align(brand_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(brand_label, 360);
    lv_obj_align(brand_label, LV_ALIGN_CENTER, 0, 30);
    lv_label_set_text(brand_label, "winDial");

    // Start in idle: active group hidden
    lv_obj_add_flag(arrow_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(bar_obj, LV_OBJ_FLAG_HIDDEN);

    lv_screen_load(scr);
    render_dirty = true;
}

void display_scroll_active(int8_t dir, uint8_t steps) {
    if (disp_state == DISP_IDLE) {
        show_active_group();
        disp_state = DISP_ACTIVE;
    }

    // Reset opacity to full (cancels any ongoing fade)
    lv_obj_set_style_opa(arrow_label, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(bar_obj, LV_OPA_COVER, 0);

    // Update arrow direction
    arrow_state.direction = dir;
    lv_label_set_text(arrow_label, dir > 0 ? "v" : "^");

    // Start bounce animation
    arrow_state.bounce_start = millis();

    // Log detents for speed bar
    for (uint8_t i = 0; i < steps; i++) log_detent();
    uint16_t w = calc_bar_width();
    lv_obj_set_width(bar_obj, (w < 10) ? 10 : w);
    lv_obj_align(bar_obj, LV_ALIGN_CENTER, 0, 30);

    last_scroll_ms = millis();
    render_dirty = true;
}

void display_update_state() {
    uint32_t now = millis();

    if (disp_state == DISP_ACTIVE) {
        uint32_t since = now - last_scroll_ms;
        if (since >= 2000) {
            // Transition to idle
            disp_state = DISP_IDLE;
            show_idle_group();
            // Set clock immediately
            String t = ntp_time_str();
            lv_label_set_text(time_label, t.substring(0, 5).c_str());
            render_dirty = true;
        } else {
            // Fade opacity: 255 at 0ms → 0 at 2000ms
            uint8_t opa = (uint8_t)(255 - (since * 255 / 2000));
            lv_obj_set_style_opa(arrow_label, opa, 0);
            lv_obj_set_style_opa(bar_obj, opa, 0);

            // Decay bar as detents age out
            uint16_t w = calc_bar_width();
            lv_obj_set_width(bar_obj, (w < 10) ? 10 : w);
            lv_obj_align(bar_obj, LV_ALIGN_CENTER, 0, 30);

            render_dirty = true;
        }
    } else {
        // IDLE: update clock every second
        static uint32_t last_clock_ms = 0;
        if (now - last_clock_ms >= 1000) {
            last_clock_ms = now;
            String t = ntp_time_str();
            // Truncate "HH:MM:SS" to "HH:MM"; "--:--:--" becomes "--:--"
            lv_label_set_text(time_label, t.substring(0, 5).c_str());
            render_dirty = true;
        }
    }
}

void display_render() {
    if (!render_dirty) return;
    uint32_t now = millis();
    if (now - last_render_ms < 33) return;   // 30 Hz cap

    if (disp_state == DISP_ACTIVE) {
        update_arrow_bounce();
    }

    lv_refr_now(lvgl_disp);
    last_render_ms = now;

    // Active: keep dirty (continuous animation/fade)
    // Idle: clear dirty (next render on clock tick)
    if (disp_state == DISP_IDLE) render_dirty = false;
}

void display_set_brightness(uint8_t level) {
    ledcWrite(0, level);
}
```

- [ ] **Step 3: Compile display module**

Run: `cd /c/Users/roarh/code/waveshare_knob && pio run -e knob 2>&1 | tail -30`

Expected: Display code compiles. Remaining errors from `main.cpp` (old code references deleted symbols like `SCREEN_CLOCK`).

---

## Task 7: Main Loop Integration

**Files:**
- Rewrite: `src/main.cpp`

- [ ] **Step 1: Replace main.cpp**

```cpp
#include <Arduino.h>
#include <lvgl.h>
#include "tusb.h"
#include "display.h"
#include "encoder.h"
#include "i2c_bus.h"
#include "haptic.h"
#include "hid_report.h"
#include "wifi_manager.h"
#include "ntp_time.h"

// ============ SCROLL PROCESSING (FSD §5.4) ============

static int32_t last_enc = 0;

// Haptic click per detent, throttled to 50 Hz (FSD §7)
static void on_scroll_detent() {
    static uint32_t last_haptic_ms = 0;
    uint32_t now = millis();
    if (now - last_haptic_ms < 20) return;
    last_haptic_ms = now;
    haptic_play(HAPTIC_CLICK_30);   // Effect 3: Strong Click 30%
}

// Read encoder delta, send HID reports, fire haptic, update display
static void process_encoder() {
    int32_t cur = encoder_get_count();
    int32_t delta = cur - last_enc;
    if (delta == 0) return;

    int8_t dir = (delta > 0) ? +1 : -1;
#ifdef INVERT_SCROLL
    dir = -dir;
#endif

    // Cap burst to 32 to prevent runaway loops (FSD §5.4)
    uint8_t steps = (uint8_t)min((int32_t)abs(delta), (int32_t)32);

    for (uint8_t i = 0; i < steps; i++) {
        send_hid_scroll(dir);
        on_scroll_detent();
    }

    display_scroll_active(dir, steps);
    last_enc = cur;
}

// ============ SETUP ============

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println("\n=== winDial Phase 1: USB HID Scroll ===");
    Serial.printf("[MAIN] Free PSRAM: %u KB\n", ESP.getFreePsram() / 1024);

    display_init();          // SPI bus, LVGL, panel sequence
    display_build_screen();  // Create LVGL objects for scroll/idle
    encoder_init();          // GPIO config, 2ms esp_timer start
    i2c_init();              // Wire.begin(11, 12) — shared bus
    haptic_init();           // DRV2605 probe, LRA, library 6
    usb_init();              // TinyUSB descriptors + start
    wifi_init();             // non-blocking WiFi.begin
    ntp_init();              // configTzTime for Europe/Oslo

    Serial.println("[MAIN] Setup complete — scroll to test");
}

// ============ MAIN LOOP (FSD §8) ============
// Target: ≤5 ms per iteration steady state.

void loop() {
    tud_task();              // 1. TinyUSB device events — never skip
    wifi_check();            // 2. Reconnect if dropped (5s debounce)
    process_encoder();       // 3. HID send + haptic + display update
    display_update_state();  // 4. Timeouts: active fade → idle
    display_render();        // 5. lv_refr_now() if dirty AND ≥33ms
    lv_timer_handler();      // 6. LVGL internal tick
}
```

- [ ] **Step 2: Full compile**

Run: `cd /c/Users/roarh/code/waveshare_knob && pio run -e knob`

Expected: **Clean compile with zero errors.** Warnings about unused functions in `touch.cpp` and `weather.cpp` are expected and harmless (those files compile but their functions are never called).

If you get linker errors about `tud_descriptor_*` being multiply defined, see Troubleshooting below.

---

## Task 8: Flash and Verify

- [ ] **Step 1: Flash firmware**

```bash
cd /c/Users/roarh/code/waveshare_knob

# Method A: PlatformIO upload (requires correct USB-C orientation for ESP32-S3)
pio run -e knob -t upload

# Method B: esptool direct (if PIO upload fails)
python -m esptool --chip esp32s3 --port COM9 --baud 460800 \
  --before default-reset --after hard-reset \
  write-flash -z --flash-mode dio --flash-freq 80m --flash-size 16MB \
  0x10000 .pio/build/knob/firmware.bin
```

Note: If the device doesn't appear on COM9, flip the USB-C cable. Only one orientation connects to the ESP32-S3.

- [ ] **Step 2: Verify USB enumeration**

Open Device Manager on Windows. Under "Human Interface Devices" or "Mice and other pointing devices," look for **"winDial Scroll Controller"**.

- No driver install dialogs should appear.
- No yellow warning icons.
- If it shows as "USB Input Device" instead of the custom name, the string descriptors may need adjustment.

- [ ] **Step 3: Test scroll**

Open a web page with scrollable content (e.g., a long article in Chrome).

| Action | Expected |
|--------|----------|
| Rotate CW slowly (1 det/sec) | Page scrolls down, 1 line per detent |
| Rotate CCW slowly | Page scrolls up |
| Rotate fast | Smooth continuous scroll |
| Stop rotating | Arrow fades over ~2s, then clock appears |

- [ ] **Step 4: Run full test procedure**

Refer to **FSD §9 — Test Procedure** for the complete 16-test checklist. Tests 1–14 are blocking for Phase 1 acceptance.

---

## Troubleshooting

### "Multiple definition of `tud_descriptor_device_cb`"

The Arduino ESP32 core provides strong (not weak) implementations of the TinyUSB descriptor callbacks. Our implementations conflict at link time.

**Fix:** Use the ESP-IDF `tinyusb_driver_install()` API instead of callbacks. Replace `usb_init()` in `hid_report.cpp`:

```cpp
#include "tinyusb.h"  // ESP-IDF wrapper (not tusb.h)

void usb_init() {
    usb_serial_init();

    const tinyusb_config_t tusb_cfg = {
        .device_descriptor = NULL,  // use callback
        .string_descriptor = NULL,
        .string_descriptor_count = 0,
        .external_phy = false,
        .configuration_descriptor = NULL,
    };
    tinyusb_driver_install(&tusb_cfg);
}
```

If this still conflicts, the nuclear option: use the Arduino `USB` + `USBHID` classes instead of raw TinyUSB:

```cpp
#include "USB.h"
#include "USBHID.h"

static USBHID hid;
// ... adapt send_hid_scroll to use hid.SendReport()
```

### `tusb.h` not found

The TinyUSB headers live inside the ESP-IDF component. With `ARDUINO_USB_MODE=0`, they should be on the include path. If not:

1. Check platform version: `pio pkg list` — needs `espressif32@6.6.0`
2. Try `#include "tinyusb.h"` (ESP-IDF wrapper) instead of `#include "tusb.h"`
3. Add to platformio.ini: `build_flags = ... -I$HOME/.platformio/packages/framework-arduinoespressif32/tools/sdk/esp32s3/include/tinyusb/tinyusb/src`

### Serial output not visible

With `ARDUINO_USB_CDC_ON_BOOT=0`, USB serial is disabled. `Serial.println()` outputs to hardware UART0 (GPIO 43/44), which is not connected to USB.

**Options:**
1. Flip USB-C cable → CH340 side on COM7 (boot logs only, not live HID+serial)
2. UDP log shipping (recommended for development):

```cpp
// Add to a new file src/log_udp.cpp
#include <WiFiUdp.h>
static WiFiUDP udp;
void log_udp(const char* msg) {
    if (WiFi.status() == WL_CONNECTED) {
        udp.beginPacket("255.255.255.255", 8888);
        udp.print(msg);
        udp.endPacket();
    }
}
// Listen: nc -u -l 8888
```

### Haptic not firing

`i2c_init()` must be called before `haptic_init()`. Check init order in `setup()`. If the DRV2605 is not detected, the touch controller's reset pin (GPIO 10) may be holding the I2C bus. Add to `i2c_init()`:

```cpp
pinMode(10, OUTPUT);
digitalWrite(10, HIGH);  // release touch controller reset
delay(50);
```
