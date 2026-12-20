#pragma once
// Final MOCHI wiring for the ESP32-S3 Zero (4 MB flash / 2 MB PSRAM).
// Change pins here only; every other file uses these names.

// Shared I2C bus: SH1106 OLED (0x3C) and PCA9685 servo driver (0x40).
#define PIN_I2C_SDA 5
#define PIN_I2C_SCL 6
#define I2C_HZ 400000
#define OLED_ADDR 0x3C
#define PCA9685_ADDR 0x40

// PCA9685 channels.
#define SERVO_CH_PAN 1  // head rotation (left/right), PCA9685 channel 1
#define SERVO_CH_TILT 2 // head up/down, PCA9685 channel 2

// INMP441 microphone (L/R tied to GND -> left slot).
#define PIN_MIC_BCLK 8
#define PIN_MIC_WS 9
#define PIN_MIC_SD 11

// MAX98357A amplifier. DIN moved from GPIO14 to GPIO4.
#define PIN_SPK_BCLK 12
#define PIN_SPK_LRC 13
#define PIN_SPK_DIN 4

// Momentary push button to GND, internal pull-up, active LOW (hold to talk).
#define PIN_BUTTON 10
#define BUTTON_DEBOUNCE_MS 40
