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
