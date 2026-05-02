# CLAUDE.md

## Project

winDial — USB HID scroll controller on Waveshare ESP32-S3 Knob Touch LCD 1.8". Currently Phase 1 (scroll only). PlatformIO + Arduino framework.

## Build & Flash

```bash
pio run -e knob            # build
pio run -e knob -t upload  # flash (USB-C must be ESP32-S3 side)
```

After flashing, COM9 disappears (device becomes HID mouse). Reflashing requires cable already connected before boot.

## Key Constraints

- **USB stack:** Must use Arduino USB library (`USB.h`, `USBHIDMouse.h`), NOT raw TinyUSB. Raw `tusb_init()` does not switch the PHY from USB-Serial-JTAG to USB-OTG on this hardware.
- **Build flags:** `build_unflags = -DARDUINO_USB_MODE=1` is required — the board definition hardcodes it and our override alone doesn't take effect.
- **Display:** `lv_anim_*` does not render. All animation is manual via `millis()`. Call `lv_refr_now()` only on state changes, never per loop.
- **Encoder:** Bidirectional switch, NOT quadrature. Timer-polled at 2ms. Do not use GPIO interrupts or quadrature libraries.
- **I2C:** Touch (0x15) and haptic (0x5A) share bus on GPIO 11/12. Phase 1 doesn't read touch. When touch returns, add haptic cooldown (300ms) to avoid I2C contention.
- **No Serial output visible:** With `ARDUINO_USB_MODE=0`, Serial goes to UART0 (not connected). Use UDP logging or CH340 side for debug.

## File Layout

- `src/main.cpp` — init order + main loop (encoder → HID → haptic → display)
- `src/hid_report.cpp` — USB HID via `USBHIDMouse`
- `src/display.cpp` — QSPI driver (top half, don't touch) + LVGL scroll/idle UI (bottom half)
- `src/encoder.cpp` — proven timer driver, do not modify
- `src/haptic.cpp` — DRV2605L, LRA, library 6
- `src/touch.cpp` / `src/weather.cpp` — compiled but not called (Phase 2)
- `include/secrets.h` — gitignored, WiFi credentials

## Don't

- Don't use raw TinyUSB API (tusb_init, tud_task, tud_hid_*)
- Don't call `lv_refr_now()` every loop iteration
- Don't use `rebuild_screen()` for active↔idle transitions (use visibility toggle)
- Don't modify encoder.cpp timer logic
- Don't commit secrets.h
