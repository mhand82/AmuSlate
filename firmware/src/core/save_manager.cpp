#include "save_manager.h"
#include <LittleFS.h>

namespace {
constexpr const char* SAVES_DIR = "/saves";
constexpr size_t MAX_SAVE_FILE_BYTES = 16384; // 16 KB ceiling per game state

void buildSavePath(const char* gameSlug, char* outPath, size_t outLen) {
    snprintf(outPath, outLen, "%s/%s.json", SAVES_DIR, gameSlug);
}
} // namespace

namespace AmuslateSave {

bool begin(bool formatOnFail) {
    if (!LittleFS.begin(formatOnFail)) {
        Serial.println("[SaveManager] LittleFS mount failed");
        return false;
    }

    if (!LittleFS.exists(SAVES_DIR)) {
        if (!LittleFS.mkdir(SAVES_DIR)) {
            Serial.println("[SaveManager] Failed to create /saves directory");
            return false;
        }
    }
    return true;
}

bool saveGame(const char* gameSlug, const JsonDocument& stateDoc) {
    if (!gameSlug || strlen(gameSlug) == 0) {
        return false;
    }

    char path[48] = {0};
    buildSavePath(gameSlug, path, sizeof(path));

    // Write to a temporary file first, then atomically rename on success
    char tmpPath[56] = {0};
    snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", path);

    File file = LittleFS.open(tmpPath, FILE_WRITE);
    if (!file) {
        Serial.printf("[SaveManager] Failed to open %s for writing\n", tmpPath);
        return false;
    }

    size_t written = serializeJson(stateDoc, file);
    file.close();

    if (written == 0 || written > MAX_SAVE_FILE_BYTES) {
        LittleFS.remove(tmpPath);
        Serial.printf("[SaveManager] Invalid serialized size (%u bytes)\n",
                      static_cast<unsigned>(written));
        return false;
    }

    if (LittleFS.exists(path)) {
        LittleFS.remove(path);
    }

    if (!LittleFS.rename(tmpPath, path)) {
        Serial.printf("[SaveManager] Failed to rename %s to %s\n", tmpPath, path);
        LittleFS.remove(tmpPath);
        return false;
    }

    return true;
}

bool loadGame(const char* gameSlug, JsonDocument& outStateDoc) {
    outStateDoc.clear();
    if (!gameSlug || strlen(gameSlug) == 0) {
        return false;
    }

    char path[48] = {0};
    buildSavePath(gameSlug, path, sizeof(path));

    if (!LittleFS.exists(path)) {
        return false;
    }

    File file = LittleFS.open(path, FILE_READ);
    if (!file) {
        Serial.printf("[SaveManager] Failed to open %s for reading\n", path);
        return false;
    }

    size_t fileSize = file.size();
    if (fileSize == 0 || fileSize > MAX_SAVE_FILE_BYTES) {
        file.close();
        Serial.printf("[SaveManager] Unexpected save size (%u bytes)\n",
                      static_cast<unsigned>(fileSize));
        return false;
    }

    DeserializationError err = deserializeJson(outStateDoc, file);
    file.close();

    if (err) {
        Serial.printf("[SaveManager] JSON parse error in %s: %s\n",
                      path, err.c_str());
        outStateDoc.clear();
        return false;
    }

    return true;
}

bool hasSave(const char* gameSlug) {
    if (!gameSlug || strlen(gameSlug) == 0) {
        return false;
    }
    char path[48] = {0};
    buildSavePath(gameSlug, path, sizeof(path));
    return LittleFS.exists(path);
}

bool deleteSave(const char* gameSlug) {
    if (!gameSlug || strlen(gameSlug) == 0) {
        return false;
    }
    char path[48] = {0};
    buildSavePath(gameSlug, path, sizeof(path));
    if (!LittleFS.exists(path)) {
        return true;
    }
    return LittleFS.remove(path);
}

size_t freeBytes() {
    if (LittleFS.totalBytes() < LittleFS.usedBytes()) {
        return 0;
    }
    return LittleFS.totalBytes() - LittleFS.usedBytes();
}

} // namespace AmuslateSave
