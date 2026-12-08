#pragma once

#include "SPI.h"
#include <cstddef>
#include <cstdint>

inline constexpr const char* FILE_READ = "r";
inline constexpr const char* FILE_APPEND = "a";
inline constexpr int CARD_NONE = 0;

struct StubSdFile {
    explicit operator bool() const { return false; }
    bool isDirectory() const { return false; }
    uint32_t size() const { return 0; }
    bool seek(uint32_t) { return false; }
    size_t read(uint8_t*, size_t) { return 0; }
    size_t write(const uint8_t*, size_t) { return 0; }
    void flush() {}
    void close() {}
};

struct StubSd {
    bool present = false;
    unsigned begins = 0;
    unsigned ends = 0;
    unsigned openCalls = 0;
    uint8_t lastCs = 0;

    bool begin(uint8_t cs, SPIClass& spi) {
        ++begins;
        lastCs = cs;
        spi.begin();
        return present;
    }
    void end() { ++ends; }
    int cardType() const { return present ? 1 : CARD_NONE; }
    StubSdFile open(const char*, const char*) { ++openCalls; return {}; }
    bool exists(const char*) const { return false; }
    bool remove(const char*) { return false; }
    bool mkdir(const char*) { return false; }
    bool rename(const char*, const char*) { return false; }
};

inline StubSd SD;
