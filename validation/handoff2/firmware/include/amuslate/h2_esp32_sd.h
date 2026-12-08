#pragma once

#include "amuslate/h2_sd_files.h"

#ifdef ARDUINO_ARCH_ESP32
#include <SPI.h>

namespace amuslate {

// The application initializes the shared SPI bus and supplies its verified CS pin.
class H2Esp32Sd final : public IH2SdBackend {
public:
    H2Esp32Sd(SPIClass& spi, int chipSelect) : spi_(spi), chipSelect_(chipSelect) {}
    Status mount() override;
    Status size(const std::string& path, uint32_t& bytes) override;
    Status read(const std::string& path, uint32_t offset, uint8_t* data, size_t length) override;
    Status append(const std::string& path, const uint8_t* data, size_t length) override;
    Status remove(const std::string& path) override;
    Status makeDirectory(const std::string& path) override;
    Status publishNew(const std::string& stage, const std::string& path) override;

private:
    bool ready() const { return mounted_ && spi_.bus(); }
    SPIClass& spi_;
    int chipSelect_;
    bool mounted_ = false;
};

}  // namespace amuslate
#endif
