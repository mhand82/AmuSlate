#include "save_manager.h"
#include <LittleFS.h>

namespace {
constexpr char SAVES_DIR[] = "/saves";
constexpr size_t MAX_SLUG_BYTES = 35;
constexpr size_t MAX_SAVE_BYTES = 16384;
constexpr char FOOTER_PREFIX[] = "\nAMUSLATE:1:";
constexpr size_t FOOTER_PREFIX_BYTES = sizeof(FOOTER_PREFIX) - 1;
constexpr size_t FOOTER_BYTES = FOOTER_PREFIX_BYTES + 8 + 1;

struct SavePaths {
    char current[48];
    char previous[53];
    char staging[53];
    char legacyTemporary[52];
};

bool savePaths(const char* slug, SavePaths& paths) {
    if (!slug) return false;
    const size_t length = strnlen(slug, MAX_SLUG_BYTES + 1);
    if (!length || length > MAX_SLUG_BYTES) return false;
    for (size_t i = 0; i < length; ++i) {
        const char c = slug[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    snprintf(paths.current, sizeof(paths.current), "%s/%s.json", SAVES_DIR, slug);
    snprintf(paths.previous, sizeof(paths.previous), "%s.bak", paths.current);
    snprintf(paths.staging, sizeof(paths.staging), "%s.next", paths.current);
    snprintf(paths.legacyTemporary, sizeof(paths.legacyTemporary), "%s.tmp", paths.current);
    return true;
}

class Checksum {
public:
    void add(const uint8_t* bytes, size_t length) {
        for (size_t i = 0; i < length; ++i) {
            _crc ^= bytes[i];
            for (uint8_t bit = 0; bit < 8; ++bit) {
                const uint32_t mask = 0U - (_crc & 1U);
                _crc = (_crc >> 1) ^ (0xedb88320U & mask);
            }
        }
    }

    uint32_t value() const { return ~_crc; }

private:
    uint32_t _crc = UINT32_MAX;
};

struct CheckpointWriter {
    File& file;
    Checksum checksum;

    size_t write(const uint8_t* bytes, size_t length) {
        const size_t written = file.write(bytes, length);
        checksum.add(bytes, written);
        return written;
    }

    size_t write(uint8_t byte) { return write(&byte, 1); }
};

enum class RecordStatus { Missing, Invalid, Unavailable, Valid };

struct PayloadReader {
    File& file;
    size_t remaining;
    bool readError = false;

    int read() {
        uint8_t byte;
        return readBytes(reinterpret_cast<char*>(&byte), 1) == 1 ? byte : -1;
    }

    size_t readBytes(char* buffer, size_t length) {
        const size_t requested = length < remaining ? length : remaining;
        if (!requested) return 0;
        const size_t bytes = file.read(reinterpret_cast<uint8_t*>(buffer), requested);
        if (bytes != requested) readError = true;
        remaining -= bytes;
        return bytes;
    }
};

bool decodeFooter(const char* footer, uint32_t& expected) {
    if (memcmp(footer, FOOTER_PREFIX, FOOTER_PREFIX_BYTES) != 0 || footer[FOOTER_BYTES - 1] != '\n') {
        return false;
    }
    for (size_t i = FOOTER_PREFIX_BYTES; i < FOOTER_BYTES - 1; ++i) {
        const char c = footer[i];
        if (c >= '0' && c <= '9') expected = (expected << 4) | static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') expected = (expected << 4) | static_cast<uint32_t>(c - 'a' + 10);
        else return false;
    }
    return true;
}

RecordStatus inspectPayload(File& file, size_t& payloadSize, bool requireChecksum) {
    payloadSize = file.size();
    if (!payloadSize || payloadSize > MAX_SAVE_BYTES + FOOTER_BYTES) return RecordStatus::Invalid;

    if (payloadSize > FOOTER_BYTES) {
        char footer[FOOTER_BYTES];
        if (!file.seek(payloadSize - FOOTER_BYTES) ||
            file.read(reinterpret_cast<uint8_t*>(footer), FOOTER_BYTES) != FOOTER_BYTES ||
            !file.seek(0)) return RecordStatus::Unavailable;
        uint32_t expected = 0;
        if (decodeFooter(footer, expected)) {
            payloadSize -= FOOTER_BYTES;
            Checksum checksum;
            uint8_t buffer[128];
            for (size_t remaining = payloadSize; remaining > 0;) {
                const size_t count = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
                if (file.read(buffer, count) != count) return RecordStatus::Unavailable;
                checksum.add(buffer, count);
                remaining -= count;
            }
            if (checksum.value() != expected) return RecordStatus::Invalid;
            return file.seek(0) ? RecordStatus::Valid : RecordStatus::Unavailable;
        }
    }
    return requireChecksum || payloadSize > MAX_SAVE_BYTES ? RecordStatus::Invalid : RecordStatus::Valid;
}

RecordStatus readCheckpoint(const char* path, JsonDocument& document, bool requireChecksum = false) {
    document.clear();
    if (!LittleFS.exists(path)) return RecordStatus::Missing;
    File file = LittleFS.open(path, FILE_READ);
    if (!file) return RecordStatus::Unavailable;
    size_t payloadSize = 0;
    const auto status = inspectPayload(file, payloadSize, requireChecksum);
    if (status != RecordStatus::Valid) return status;
    PayloadReader reader{file, payloadSize};
    const DeserializationError error = deserializeJson(document, reader);
    if (reader.readError || error == DeserializationError::NoMemory) return RecordStatus::Unavailable;
    if (error) return RecordStatus::Invalid;
    // Legacy saves contain only JSON. A damaged footer must never be mistaken
    // for a legacy save just because the preceding JSON is still readable.
    for (int c = reader.read(); c != -1; c = reader.read()) {
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') return RecordStatus::Invalid;
    }
    return reader.readError ? RecordStatus::Unavailable : RecordStatus::Valid;
}

bool stageCheckpoint(const char* path, const JsonDocument& state, size_t size) {
    File file = LittleFS.open(path, FILE_WRITE);
    if (!file) return false;
    CheckpointWriter writer{file, {}};
    if (serializeJson(state, writer) != size || file.getWriteError()) return false;
    char footer[FOOTER_BYTES + 1];
    snprintf(footer, sizeof(footer), "%s%08lx\n", FOOTER_PREFIX,
             static_cast<unsigned long>(writer.checksum.value()));
    if (file.write(reinterpret_cast<const uint8_t*>(footer), FOOTER_BYTES) != FOOTER_BYTES ||
        file.getWriteError()) return false;
    file.close();
    JsonDocument verified;
    return readCheckpoint(path, verified, true) == RecordStatus::Valid;
}
} // namespace

namespace AmuslateSave {

bool begin(bool formatOnFail) {
    if (!LittleFS.begin(formatOnFail)) return false;
    return LittleFS.exists(SAVES_DIR) || LittleFS.mkdir(SAVES_DIR);
}

bool saveGame(const char* gameSlug, const JsonDocument& stateDoc) {
    SavePaths paths;
    if (!savePaths(gameSlug, paths) || stateDoc.overflowed()) return false;
    const size_t size = measureJson(stateDoc);
    if (!size || size > MAX_SAVE_BYTES || !stageCheckpoint(paths.staging, stateDoc, size)) return false;

    // LittleFS atomically replaces a file of the same type on rename. Keep a
    // readable checkpoint throughout both renames, including a boot between them.
    RecordStatus current;
    {
        JsonDocument checkpoint;
        current = readCheckpoint(paths.current, checkpoint);
        if ((current == RecordStatus::Missing || current == RecordStatus::Invalid) &&
            !LittleFS.exists(paths.previous) &&
            readCheckpoint(paths.legacyTemporary, checkpoint) == RecordStatus::Valid &&
            !LittleFS.rename(paths.legacyTemporary, paths.previous)) return false;
    }
    if (current == RecordStatus::Unavailable) return false;
    if (current == RecordStatus::Valid && !LittleFS.rename(paths.current, paths.previous)) return false;
    return LittleFS.rename(paths.staging, paths.current);
}

bool loadGame(const char* gameSlug, JsonDocument& outStateDoc) {
    SavePaths paths;
    if (savePaths(gameSlug, paths)) {
        for (const char* path : { paths.current, paths.previous, paths.legacyTemporary }) {
            if (readCheckpoint(path, outStateDoc) == RecordStatus::Valid) return true;
        }
    }
    outStateDoc.clear();
    return false;
}

bool hasSave(const char* gameSlug) {
    JsonDocument checkpoint;
    return loadGame(gameSlug, checkpoint);
}

bool deleteSave(const char* gameSlug) {
    SavePaths paths;
    if (!savePaths(gameSlug, paths)) return false;
    for (const char* path : { paths.staging, paths.legacyTemporary, paths.previous, paths.current }) {
        if (LittleFS.exists(path) && !LittleFS.remove(path)) return false;
    }
    return true;
}

size_t freeBytes() {
    const size_t total = LittleFS.totalBytes();
    const size_t used = LittleFS.usedBytes();
    return used <= total ? total - used : 0;
}

} // namespace AmuslateSave
