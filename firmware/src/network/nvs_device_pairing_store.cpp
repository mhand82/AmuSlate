#include "nvs_device_pairing_store.h"

#include <esp_flash_encrypt.h>
#include <esp_partition.h>
#include <mbedtls/platform_util.h>
#include <nvs_flash.h>
#include <string.h>

namespace {
constexpr char NAMESPACE[] = "amuslate-pair";
constexpr char RECORD_KEY[] = "record";
}

NvsDevicePairingStore::NvsDevicePairingStore(const char* nvsPartition, const char* keyPartition)
    : _nvsPartition(nvsPartition), _keyPartition(keyPartition) {}

NvsDevicePairingStore::~NvsDevicePairingStore() {
    if (_handle) nvs_close(_handle);
}

bool NvsDevicePairingStore::begin() {
    if (_handle) return true;
    if (!_nvsPartition || !*_nvsPartition || strcmp(_nvsPartition, "nvs") == 0 ||
        !_keyPartition || !*_keyPartition || !esp_flash_encryption_enabled()) return false;

    const auto* data = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, _nvsPartition);
    const auto* keys = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS, _keyPartition);
    if (!data || !keys || !keys->encrypted) return false;

    nvs_sec_cfg_t security = {};
    esp_err_t status = nvs_flash_read_security_cfg(keys, &security);
    if (status == ESP_OK) status = nvs_flash_secure_init_partition(_nvsPartition, &security);
    mbedtls_platform_zeroize(&security, sizeof(security));
    if (status != ESP_OK) return false;
    return nvs_open_from_partition(_nvsPartition, NAMESPACE, NVS_READWRITE, &_handle) == ESP_OK;
}

DevicePairingStore::ReadResult NvsDevicePairingStore::read(DevicePairingRecord& record) {
    if (!_handle) return ReadResult::Error;
    size_t length = sizeof(record);
    const auto status = nvs_get_blob(_handle, RECORD_KEY, &record, &length);
    if (status == ESP_ERR_NVS_NOT_FOUND) return ReadResult::Empty;
    if (status != ESP_OK || length != sizeof(record)) {
        mbedtls_platform_zeroize(&record, sizeof(record));
        return ReadResult::Error;
    }
    return ReadResult::Loaded;
}

bool NvsDevicePairingStore::write(const DevicePairingRecord& record) {
    return _handle && nvs_set_blob(_handle, RECORD_KEY, &record, sizeof(record)) == ESP_OK &&
           nvs_commit(_handle) == ESP_OK;
}

bool NvsDevicePairingStore::clear() {
    if (!_handle) return false;
    const auto status = nvs_erase_key(_handle, RECORD_KEY);
    return status == ESP_ERR_NVS_NOT_FOUND || (status == ESP_OK && nvs_commit(_handle) == ESP_OK);
}
