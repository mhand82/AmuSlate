#include "online_identifiers.h"

#include <esp_random.h>
#include <mbedtls/md.h>
#include <mbedtls/platform_util.h>
#include <string.h>

namespace {
constexpr char HEX[] = "0123456789abcdef";

bool isHexDigit(char value) {
    return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f');
}

void hexEncode(const uint8_t* bytes, size_t length, char* destination) {
    for (size_t i = 0; i < length; ++i) {
        destination[2 * i] = HEX[bytes[i] >> 4];
        destination[2 * i + 1] = HEX[bytes[i] & 0x0f];
    }
    destination[2 * length] = '\0';
}
} // namespace

namespace AmuslateIdentifiers {

bool isUuid(const char* value) {
    if (!value || strnlen(value, 37) != 36) return false;
    for (size_t i = 0; i < 36; ++i) {
        const bool separator = i == 8 || i == 13 || i == 18 || i == 23;
        if (separator ? value[i] != '-' : !isHexDigit(value[i])) return false;
    }
    return true;
}

bool isLowerHex(const char* value, size_t digits) {
    if (!value || strnlen(value, digits + 1) != digits) return false;
    for (size_t i = 0; i < digits; ++i) {
        if (!isHexDigit(value[i])) return false;
    }
    return true;
}

void createUuid(char (&value)[37]) {
    uint8_t bytes[16];
    esp_fill_random(bytes, sizeof(bytes));
    bytes[6] = (bytes[6] & 0x0f) | 0x40;
    bytes[8] = (bytes[8] & 0x3f) | 0x80;
    size_t offset = 0;
    for (size_t i = 0; i < sizeof(bytes); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) value[offset++] = '-';
        value[offset++] = HEX[bytes[i] >> 4];
        value[offset++] = HEX[bytes[i] & 0x0f];
    }
    value[offset] = '\0';
}

void randomHex(char* destination, size_t bytes) {
    uint8_t entropy[32];
    // A caller supplies space for two hexadecimal digits per byte plus NUL.
    if (!destination || bytes > sizeof(entropy)) return;
    esp_fill_random(entropy, bytes);
    hexEncode(entropy, bytes, destination);
    mbedtls_platform_zeroize(entropy, sizeof(entropy));
}

bool sha256Hex(const char* value, char (&digest)[65]) {
    if (!value) return false;
    uint8_t hash[32];
    const auto* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!info || mbedtls_md(info, reinterpret_cast<const unsigned char*>(value), strlen(value), hash) != 0) {
        return false;
    }
    hexEncode(hash, sizeof(hash), digest);
    return true;
}

} // namespace AmuslateIdentifiers
