#pragma once
#include <Arduino.h>

// ============================================================================
// Amuslate UI, Display & Haptic Constants
// ============================================================================

namespace AmuslateUI {

// --- Display Geometry (GDEY075T7-T01 Landscape) ---
constexpr uint16_t SCREEN_WIDTH  = 800;
constexpr uint16_t SCREEN_HEIGHT = 480;

// --- Memory Discipline (ESP32-WROOM-32D without PSRAM) ---
// Full 1-bit buffer = 48,000 bytes; 4-level grayscale = 96,000 bytes.
// Paged rendering divides the screen into horizontal bands to preserve heap
// for Wi-Fi, ESP-NOW, and Supabase TLS handshakes.
constexpr uint8_t  RENDER_PAGES       = 4;
constexpr uint16_t PAGE_HEIGHT        = SCREEN_HEIGHT / RENDER_PAGES; // 120 px
constexpr size_t   BUFFER_1BIT_BYTES  = (SCREEN_WIDTH * SCREEN_HEIGHT) / 8;

// --- Clean HUD & Status Bar Policy ---
// Rule: Never render hardware titles, MCU names, or sensor models on screen.
constexpr bool     SHOW_HARDWARE_LABELS = false;
constexpr bool     SHOW_BATTERY_ICON    = true;
constexpr bool     SHOW_BATTERY_PERCENT = true;

// --- Left-Side Menu & Board Layout (Matches chess v.1 Approved Flow) ---
constexpr uint16_t SIDEBAR_WIDTH      = 180;
constexpr uint16_t STATUS_BAR_HEIGHT  = 36;
constexpr uint16_t CONTENT_X_OFFSET   = SIDEBAR_WIDTH;
constexpr uint16_t CONTENT_WIDTH      = SCREEN_WIDTH - SIDEBAR_WIDTH; // 620 px
constexpr uint16_t CONTENT_HEIGHT     = SCREEN_HEIGHT;

// Touch target minimums for reliable GT911 finger input
constexpr uint16_t MIN_TOUCH_TARGET   = 44;
constexpr uint16_t TOUCH_DEBOUNCE_MS  = 160;

// --- Battery Monitoring (3.7V 3000mAh LiPo) ---
constexpr float    BAT_VOLTAGE_FULL   = 4.20f;
constexpr float    BAT_VOLTAGE_EMPTY  = 3.30f;
constexpr float    BAT_DIVIDER_RATIO  = 2.0f;  // Adjust to match your resistor divider
constexpr uint32_t BAT_POLL_INTERVAL_MS = 60000;

// --- DRV2605L LRA Haptic Waveform Library IDs (TI ROM Library 6 - LRA) ---
// Audio is omitted; all UI feedback routes through these tactile effects.
constexpr uint8_t HAPTIC_TAP_LIGHT     = 1;   // Strong Click 100% (menu / piece select)
constexpr uint8_t HAPTIC_MOVE_CONFIRM  = 14;  // Strong Buzz / Crisp confirmation
constexpr uint8_t HAPTIC_INVALID_MOVE  = 47;  // Buzz 100% (rejected action)
constexpr uint8_t HAPTIC_TURN_NOTIFY   = 10;  // Double Click 100% (opponent move ready)
constexpr uint8_t HAPTIC_GAME_OVER     = 52;  // Pulsing Strong 1 (win/loss alert)

// --- Refresh & Sleep Timing ---
constexpr uint8_t  PARTIAL_REFRESH_LIMIT = 8;      // Full refresh every N partial updates to clear ghosting
constexpr uint32_t IDLE_SLEEP_TIMEOUT_MS = 300000; // 5 min inactivity -> deep sleep

} // namespace AmuslateUI
