#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// ============================================================================
// Amuslate LittleFS Persistent Save Manager (ESP32-WROOM-32D)
// Stores compact JSON game states under `/saves/<game_slug>.json`
// ============================================================================

namespace AmuslateSave {

// Initializes LittleFS and ensures `/saves` directory exists
bool begin(bool formatOnFail = true);

// Saves a game's JSON state document to `/saves/<gameSlug>.json`
bool saveGame(const char* gameSlug, const JsonDocument& stateDoc);

// Loads `/saves/<gameSlug>.json` into `outStateDoc`
bool loadGame(const char* gameSlug, JsonDocument& outStateDoc);

// Checks whether a saved state file exists for `gameSlug`
bool hasSave(const char* gameSlug);

// Deletes `/saves/<gameSlug>.json` (e.g., on match completion or reset)
bool deleteSave(const char* gameSlug);

// Returns available bytes on the LittleFS partition (0 if unmounted)
size_t freeBytes();

} // namespace AmuslateSave
