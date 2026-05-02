#pragma once
#include <stdint.h>
#include <stddef.h>

extern const uint8_t hid_report_descriptor[];
extern const size_t  hid_report_descriptor_len;

// Compute serial string from ESP32 MAC — call before USB init
void usb_serial_init();
