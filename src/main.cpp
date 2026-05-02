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
    encoder_init();          // GPIO config, esp_timer start
    last_enc = encoder_get_count();  // sync to prevent phantom burst on boot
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
