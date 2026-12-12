#pragma once

#include <Arduino.h>
#include <LittleFS.h>
#include <esp_partition.h>

inline bool mountPrototypeStorage(const char* label) {
    const auto* partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, label);
    if (!partition) return false;
    if (LittleFS.begin(false, "/littlefs", 10, label)) return true;
    uint8_t bytes[512];
    for (size_t offset = 0; offset < partition->size; offset += sizeof(bytes)) {
        size_t count = min(sizeof(bytes), size_t(partition->size - offset));
        if (esp_partition_read(partition, offset, bytes, count) != ESP_OK) return false;
        for (size_t i = 0; i < count; ++i) if (bytes[i] != 0xFF) return false;
    }
    Serial.println("OS_PROTOTYPE blank data partition; initializing LittleFS");
    return LittleFS.begin(true, "/littlefs", 10, label);
}

inline bool testPrototypeStorage(uint32_t& boots) {
    constexpr const char* path = "/prototype-boot-count.bin";
    constexpr const char* stage = "/prototype-boot-count.stage";
    if (LittleFS.exists(path)) {
        File input = LittleFS.open(path, "r");
        if (!input || input.size() != sizeof(boots) ||
            input.read(reinterpret_cast<uint8_t*>(&boots), sizeof(boots)) != sizeof(boots)) return false;
    }
    if (boots == UINT32_MAX) return false;
    ++boots;
    File output = LittleFS.open(stage, "w");
    if (!output || output.write(reinterpret_cast<const uint8_t*>(&boots), sizeof(boots)) != sizeof(boots)) return false;
    output.close();
    if (!LittleFS.rename(stage, path)) return false;
    File verify = LittleFS.open(path, "r");
    uint32_t observed = 0;
    return verify && verify.size() == sizeof(observed) &&
           verify.read(reinterpret_cast<uint8_t*>(&observed), sizeof(observed)) == sizeof(observed) &&
           observed == boots;
}
