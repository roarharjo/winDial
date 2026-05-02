#include "i2c_bus.h"
#include "board_pins.h"
#include <Wire.h>
#include <Arduino.h>

void i2c_init() {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setClock(400000);
    Serial.println("[I2C ] Bus ready (SDA=11, SCL=12, 400kHz)");
}
