#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// ============================================================================
// Amuslate LittleFS Persistent Save Manager (ESP32-WROOM-32D)
// Stores compact JSON game states under `/saves/<game_slug>.json`
// ============================================================================

namespace AmuslateSave {

// Mounts LittleFS without formatting by default and ensures `/saves` exists
bool begin(bool formatOnFail = false);

// Atomically commits a verified checkpoint and retains the previous valid save
bool saveGame(const char* gameSlug, const JsonDocument& stateDoc);

// Loads the newest readable checkpoint, including legacy JSON saves
bool loadGame(const char* gameSlug, JsonDocument& outStateDoc);

// Checks whether a readable checkpoint exists for `gameSlug`
bool hasSave(const char* gameSlug);

// Deletes the current checkpoint and its recovery files
bool deleteSave(const char* gameSlug);

// Returns available bytes on the LittleFS partition (0 if unmounted)
size_t freeBytes();

} // namespace AmuslateSave
