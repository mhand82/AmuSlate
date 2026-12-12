#include "amuslate/h2_esp32_pin_store.h"
#include "amuslate/h2_memory_diagnostics.h"

#ifdef ARDUINO_ARCH_ESP32
#include <esp_flash_encrypt.h>
#include <esp_partition.h>
#include <esp_secure_boot.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/platform_util.h>
#include <nvs_flash.h>
#include <algorithm>

namespace amuslate {
namespace {

constexpr const char* kDataPartition = "amuslate_sec";
constexpr char kDeviceMagic[] = "H2D1";
constexpr size_t kOwnerOffset = 4;
constexpr size_t kDeviceOffset = kOwnerOffset + 36;
constexpr size_t kTokenOffset = kDeviceOffset + 36;
constexpr size_t kConsentOffset = kTokenOffset + 64;

struct DeviceBytes {
    std::array<char, kConsentOffset + 1> data{};
    ~DeviceBytes() { mbedtls_platform_zeroize(data.data(), data.size()); }
};

struct Slot {
    char nameSpace[14]{};
    char key[14]{};
};

bool slotFor(const std::string& account, Slot& slot) {
    if (!isH2PlayerAccountId(account)) return false;
    // Base32 encodes every UUID bit into two NVS names without a hash collision.
    constexpr char alphabet[] = "abcdefghijklmnopqrstuvwxyz234567";
    unsigned bits = 0;
    unsigned available = 0;
    size_t index = 0;
    auto emit = [&](unsigned value) {
        if (index < 13) slot.nameSpace[index] = alphabet[value];
        else slot.key[index - 13] = alphabet[value];
        ++index;
    };
    for (char c : account) {
        if (c == '-') continue;
        const auto nibble = static_cast<unsigned>(c <= '9' ? c - '0' : c - 'a' + 10);
        bits = (bits << 4) | nibble;
        available += 4;
        if (available >= 5) {
            available -= 5;
            emit((bits >> available) & 31U);
        }
    }
    if (available) emit((bits << (5 - available)) & 31U);
    return true;
}

Status nvsStatus(esp_err_t error) {
    switch (error) {
        case ESP_OK: return Status::Ok;
        case ESP_ERR_NVS_NOT_FOUND: return Status::NotFound;
        case ESP_ERR_NVS_INVALID_LENGTH:
        case ESP_ERR_NVS_TYPE_MISMATCH: return Status::Corrupted;
        case ESP_ERR_NVS_NOT_ENOUGH_SPACE: return Status::NoSpace;
        default: return Status::IoFail;
    }
}

}  // namespace

Status H2Esp32PinStore::begin() {
    if (ready_) return Status::Ok;
#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
    if (esp_get_flash_encryption_mode() != ESP_FLASH_ENC_MODE_RELEASE ||
        !esp_secure_boot_enabled()) return Status::AuthRequired;
    const auto* data = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, kDataPartition);
    const auto* keys = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS, "amuslate_keys");
    if (!data || data->encrypted || !keys || !keys->encrypted || keys->size < 4096) {
        return Status::AuthRequired;
    }
    nvs_sec_cfg_t config{};
    auto result = nvs_flash_read_security_cfg(keys, &config);
    if (result == ESP_OK) result = nvs_flash_secure_init_partition(kDataPartition, &config);
    mbedtls_platform_zeroize(&config, sizeof(config));
    ready_ = result == ESP_OK;
    return nvsStatus(result);
#else
    return Status::AuthRequired;
#endif
}

Status H2Esp32PinStore::read(const std::string& account,
                           std::array<uint8_t, kH2ProtectedPinBytes>& record) {
    if (!ready_) return Status::NotMounted;
    Slot slot;
    if (!slotFor(account, slot)) return Status::BadArg;
    nvs_handle_t handle;
    auto result = nvs_open_from_partition(kDataPartition, slot.nameSpace, NVS_READONLY, &handle);
    if (result != ESP_OK) return nvsStatus(result);
    size_t bytes = record.size();
    result = nvs_get_blob(handle, slot.key, record.data(), &bytes);
    nvs_close(handle);
    return result == ESP_OK && bytes != record.size() ? Status::Corrupted : nvsStatus(result);
}

Status H2Esp32PinStore::write(const std::string& account,
                            const std::array<uint8_t, kH2ProtectedPinBytes>& record) {
    if (!ready_) return Status::NotMounted;
    Slot slot;
    if (!slotFor(account, slot)) return Status::BadArg;
    nvs_handle_t handle;
    auto result = nvs_open_from_partition(kDataPartition, slot.nameSpace, NVS_READWRITE, &handle);
    if (result != ESP_OK) return nvsStatus(result);
    result = nvs_set_blob(handle, slot.key, record.data(), record.size());
    if (result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    return nvsStatus(result);
}

Status H2Esp32PinStore::erase(const std::string& account) {
    if (!ready_) return Status::NotMounted;
    Slot slot;
    if (!slotFor(account, slot)) return Status::BadArg;
    nvs_handle_t handle;
    auto result = nvs_open_from_partition(kDataPartition, slot.nameSpace, NVS_READWRITE, &handle);
    if (result != ESP_OK) return nvsStatus(result);
    result = nvs_erase_key(handle, slot.key);
    if (result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    return result == ESP_ERR_NVS_NOT_FOUND ? Status::Ok : nvsStatus(result);
}

Status H2Esp32PinStore::randomSalt(uint8_t* salt) {
    if (!ready_) return Status::NotMounted;
    wifi_ap_record_t accessPoint{};
    if (esp_wifi_sta_get_ap_info(&accessPoint) != ESP_OK) return Status::AuthRequired;
    esp_fill_random(salt, kH2PinSaltBytes);
    return Status::Ok;
}

Status H2Esp32PinStore::derivePin(std::string_view pin, const uint8_t* salt, uint8_t* digest) {
    if (!ready_) return Status::NotMounted;
    [[maybe_unused]] const H2MemoryDiagnostics diagnostics("pin_pbkdf2");
    mbedtls_md_context_t context;
    mbedtls_md_init(&context);
    const auto* sha256 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    auto result = mbedtls_md_setup(&context, sha256, 1);
    if (result == 0) {
        result = mbedtls_pkcs5_pbkdf2_hmac(&context,
            reinterpret_cast<const uint8_t*>(pin.data()), pin.size(), salt, kH2PinSaltBytes,
            kH2PinPbkdf2Rounds, kH2PinDigestBytes, digest);
    }
    mbedtls_md_free(&context);
    return result == 0 ? Status::Ok : Status::IoFail;
}

Status H2Esp32PinStore::loadDevice(H2DeviceBinding& binding) {
    if (!ready_) return Status::NotMounted;
    nvs_handle_t handle;
    auto result = nvs_open_from_partition(kDataPartition, "device", NVS_READONLY, &handle);
    if (result != ESP_OK) return nvsStatus(result);
    DeviceBytes record;
    size_t size = record.data.size();
    result = nvs_get_blob(handle, "binding", record.data.data(), &size);
    nvs_close(handle);
    if (result != ESP_OK) return nvsStatus(result);
    const auto* bytes = record.data.data();
    const std::string_view owner(bytes + kOwnerOffset, 36), device(bytes + kDeviceOffset, 36);
    if (size != record.data.size() || std::string_view(bytes, 4) != kDeviceMagic ||
        !isH2CanonicalUuid(owner) || !isH2CanonicalUuid(device) ||
        (bytes[kConsentOffset] != 0 && bytes[kConsentOffset] != 1 &&
         bytes[kConsentOffset] != 2)) return Status::Corrupted;
    const bool cleanupPending = bytes[kConsentOffset] == 2;
    if (cleanupPending && std::any_of(bytes + kTokenOffset, bytes + kConsentOffset,
                                     [](char byte) { return byte != 0; })) return Status::Corrupted;
    binding.owner = owner;
    binding.device = device;
    std::copy_n(bytes + kTokenOffset, binding.deviceToken.size(), binding.deviceToken.begin());
    binding.tracking = bytes[kConsentOffset] == 1;
    binding.cleanupPending = cleanupPending;
    return Status::Ok;
}

Status H2Esp32PinStore::saveDevice(const H2DeviceBinding& binding) {
    if (!ready_) return Status::NotMounted;
    if (!isH2CanonicalUuid(binding.owner) || !isH2CanonicalUuid(binding.device) ||
        (binding.cleanupPending && (binding.tracking ||
         std::any_of(binding.deviceToken.begin(), binding.deviceToken.end(),
                     [](char byte) { return byte != 0; })))) return Status::BadArg;
    DeviceBytes record;
    auto* bytes = record.data.data();
    std::copy_n(kDeviceMagic, 4, bytes);
    std::copy(binding.owner.begin(), binding.owner.end(), bytes + kOwnerOffset);
    std::copy(binding.device.begin(), binding.device.end(), bytes + kDeviceOffset);
    std::copy(binding.deviceToken.begin(), binding.deviceToken.end(), bytes + kTokenOffset);
    bytes[kConsentOffset] = binding.cleanupPending ? 2 : (binding.tracking ? 1 : 0);
    nvs_handle_t handle;
    auto result = nvs_open_from_partition(kDataPartition, "device", NVS_READWRITE, &handle);
    if (result != ESP_OK) return nvsStatus(result);
    result = nvs_set_blob(handle, "binding", bytes, record.data.size());
    if (result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    return nvsStatus(result);
}

Status H2Esp32PinStore::eraseDevice() {
    if (!ready_) return Status::NotMounted;
    nvs_handle_t handle;
    auto result = nvs_open_from_partition(kDataPartition, "device", NVS_READWRITE, &handle);
    if (result != ESP_OK) return nvsStatus(result);
    result = nvs_erase_key(handle, "binding");
    if (result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    return result == ESP_ERR_NVS_NOT_FOUND ? Status::Ok : nvsStatus(result);
}

}  // namespace amuslate
#endif
