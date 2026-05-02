#include "hid_report.h"
#include "USB.h"
#include "USBHIDMouse.h"

static USBHIDMouse Mouse;

void usb_init() {
    USB.manufacturerName("winDial");
    USB.productName("winDial Scroll Controller");
    USB.usbPower(500);
    Mouse.begin();
    USB.begin();
}

// Send a single scroll report: direction = +1 (down) or -1 (up).
void send_hid_scroll(int8_t direction) {
    Mouse.move(0, 0, direction);
}
