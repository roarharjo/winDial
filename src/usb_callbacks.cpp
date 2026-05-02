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
