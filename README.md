# winDial

A USB scroll controller built on the Waveshare ESP32-S3 Knob Touch LCD 1.8". Plug into any computer — no drivers, no software, no setup. Rotate the knob to scroll. The round display shows directional feedback while scrolling and a clock while idle. Each detent delivers a subtle haptic click through the aluminum housing.

## How It Works

The encoder fires scroll events over USB HID as a standard mouse wheel. Every OS recognizes it immediately — Windows, macOS, Linux. The device enumerates as **"winDial Scroll Controller"** under HID.

**Scrolling:** CW = down, CCW = up. One detent = one scroll line. Fast rotation sends bursts of scroll events.

**Display:** An arrow and speed bar appear during rotation, bouncing per detent. After 2 seconds of inactivity, the display fades to a clock synced via NTP over WiFi.

**Haptic:** A DRV2605L linear resonance actuator clicks per detent at slow speeds and merges into a low buzz at high speeds.

## Hardware

- **MCU:** ESP32-S3, 240MHz dual-core, 16MB flash, 8MB PSRAM
- **Display:** 360x360 round IPS LCD (ST77916 over QSPI)
- **Input:** Bidirectional switch encoder (not quadrature)
- **Haptic:** DRV2605L LRA motor, library 6
- **Touch:** CST816T capacitive (reserved for Phase 2)
- **Connectivity:** WiFi for NTP clock sync

Based on the [Waveshare ESP32-S3-Touch-LCD-1.28](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.28) knob form factor.

## Building

Requires [PlatformIO](https://platformio.org/).

```bash
# Create your secrets file from the template
cp include/secrets.example.h include/secrets.h
# Edit secrets.h with your WiFi credentials and timezone

# Build
pio run -e knob

# Flash (USB-C must be oriented for the ESP32-S3 side)
pio run -e knob -t upload
```

**USB-C orientation matters.** This board has two ESP chips selected by cable orientation. If the device doesn't appear on COM9, flip the cable.

**After flashing**, the device becomes an HID mouse — COM9 disappears. To reflash, the cable must already be connected in the correct orientation before the device boots.

## Project Structure

```
src/
  main.cpp            Main loop: encoder -> HID scroll -> haptic -> display
  hid_report.cpp      USB HID mouse via Arduino TinyUSB
  display.cpp         QSPI driver + two-state scroll/idle display (LVGL 9.2)
  encoder.cpp         Timer-polled bidirectional switch driver (2ms)
  haptic.cpp          DRV2605L LRA haptic feedback
  i2c_bus.cpp         Shared I2C bus init (touch + haptic)
  wifi_manager.cpp    WiFi STA with auto-reconnect
  ntp_time.cpp        NTP time sync (Europe/Oslo)
include/
  board_pins.h        GPIO pin assignments
  secrets.example.h   Template for WiFi credentials
```

## Phase 2

Phase 1 delivers scroll-only HID. Phase 2 adds composite HID (volume control, Surface Dial), touch input for mode switching, and multiple display screens per mode. See `PHASE2-HANDOVER.md` for details.

## License

Private project.
