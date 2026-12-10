#include "provisioning_input.h"

#include "../network/online_identifiers.h"
#include <ArduinoJson.h>
#include <mbedtls/platform_util.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

namespace {

class WipingAllocator final : public ArduinoJson::Allocator {
public:
    void* allocate(size_t size) override {
        if (size > SIZE_MAX - sizeof(Header)) return nullptr;
        auto* header = static_cast<Header*>(malloc(sizeof(Header) + size));
        if (!header) return nullptr;
        header->size = size;
        return header + 1;
    }

    void deallocate(void* pointer) override {
        if (!pointer) return;
        auto* header = static_cast<Header*>(pointer) - 1;
        mbedtls_platform_zeroize(pointer, header->size);
        free(header);
    }

    void* reallocate(void* pointer, size_t size) override {
        if (!pointer) return allocate(size);
        if (!size) {
            deallocate(pointer);
            return nullptr;
        }
        void* replacement = allocate(size);
        if (!replacement) return nullptr;
        const size_t previous = (static_cast<Header*>(pointer) - 1)->size;
        memcpy(replacement, pointer, previous < size ? previous : size);
        deallocate(pointer);
        return replacement;
    }

private:
    struct alignas(max_align_t) Header { size_t size; };
};

struct LineReader {
    const char* cursor;
    size_t remaining;

    int read() {
        if (!remaining) return -1;
        --remaining;
        return static_cast<unsigned char>(*cursor++);
    }

    size_t readBytes(char* result, size_t count) {
        count = count < remaining ? count : remaining;
        memcpy(result, cursor, count);
        remaining -= count;
        cursor += count;
        return count;
    }
};

bool boundedText(const char* value, size_t actual, size_t minimum, size_t maximum) {
    if (!value || actual < minimum || actual > maximum || strnlen(value, actual + 1) != actual) return false;
    for (size_t i = 0; i < actual; ++i) {
        const auto character = static_cast<unsigned char>(value[i]);
        if (character < 32 || character == 127) return false;
    }
    return true;
}
} // namespace

bool parseProvisioningLine(const char* line, size_t length, bool needsSetupKey, ProvisioningInput& output) {
    mbedtls_platform_zeroize(&output, sizeof(output));
    if (!line || length == 0 || length > 480 || memchr(line, '\0', length)) return false;
    while (length && (line[length - 1] == ' ' || line[length - 1] == '\t')) --length;
    if (!length || line[length - 1] != '}') return false;

    LineReader reader{line, length};
    WipingAllocator allocator;
    JsonDocument json(&allocator);
    if (deserializeJson(json, reader, DeserializationOption::NestingLimit(2)) || reader.remaining) return false;
    const JsonObjectConst fields = json.as<JsonObjectConst>();
    const JsonString ssid = fields["ssid"].as<JsonString>();
    const JsonString password = fields["password"].as<JsonString>();
    const JsonString key = fields["setup_key"].as<JsonString>();
    const auto keyCount = needsSetupKey ? 3U : 2U;
    if (fields.size() != keyCount || !boundedText(ssid.c_str(), ssid.size(), 1, 32) ||
        !boundedText(password.c_str(), password.size(), 0, 63) ||
        (password.size() != 0 && password.size() < 8) ||
        (needsSetupKey && (key.size() != 64 || !AmuslateIdentifiers::isLowerHex(key.c_str(), 64)))) return false;

    memcpy(output.network.ssid, ssid.c_str(), ssid.size());
    memcpy(output.network.password, password.c_str(), password.size());
    if (needsSetupKey) memcpy(output.setupKey, key.c_str(), key.size());
    return true;
}
