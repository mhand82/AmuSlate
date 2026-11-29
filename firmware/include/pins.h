#pragma once
#include <Arduino.h>

// ============================================================================
// Amuslate Pin Definitions (ESP32-WROOM-32D + ESP32-L / ESP32-FTS02)
// ============================================================================

// --- Shared SPI Bus (VSPI) ---
// Used by GDEY075T7-T01 7.5" E-Ink Display & ESP32-FTS02 microSD Slot
constexpr int8_t PIN_SPI_SCK  = 18;
constexpr int8_t PIN_SPI_MISO = 19; // Required for microSD reads
constexpr int8_t PIN_SPI_MOSI = 23;

// --- Good Display GDEY075T7-T01 (800x480 E-Ink) ---
constexpr int8_t PIN_EPD_CS   = 5;
constexpr int8_t PIN_EPD_DC   = 17;
constexpr int8_t PIN_EPD_RST  = 16;
constexpr int8_t PIN_EPD_BUSY = 4;

// --- microSD Card (ESP32-FTS02) ---
constexpr int8_t PIN_SD_CS    = 13;

// --- Shared I2C Bus (GT911 Touch + DRV2605L Haptics) ---
constexpr int8_t PIN_I2C_SDA  = 21;
constexpr int8_t PIN_I2C_SCL  = 22;

// --- GT911 Capacitive Touch Controller ---
constexpr int8_t PIN_TOUCH_INT = 27;
constexpr int8_t PIN_TOUCH_RST = 26;
constexpr uint8_t I2C_ADDR_GT911_PRIMARY   = 0x5D;
constexpr uint8_t I2C_ADDR_GT911_SECONDARY = 0x14;

// --- DRV2605L LRA Haptic Driver ---
constexpr int8_t PIN_HAPTIC_EN = 25; // Optional hardware enable (tie HIGH if unused)
constexpr uint8_t I2C_ADDR_DRV2605L = 0x5A;

// --- Battery Voltage Sense (YDL 3.7V 3000mAh LiPo via Voltage Divider) ---
// ADC1 channel used so Wi-Fi / ESP-NOW remains operational during readings
constexpr int8_t PIN_BAT_ADC   = 34; // Input-only ADC1_CH6

// --- Optional Wake / Mode Button ---
constexpr int8_t PIN_WAKE_BTN  = 33; // RTC GPIO for deep-sleep wake
