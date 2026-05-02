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

static const char lang_desc[] = {0x09, 0x04};

static const char* string_desc_arr[] = {
    lang_desc,                          // 0: Language (English US)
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
