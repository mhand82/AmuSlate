#include "amuslate/h2_esp32_sd.h"

#ifdef ARDUINO_ARCH_ESP32
#include <SD.h>
#include <driver/gpio.h>

namespace amuslate {

Status H2Esp32Sd::mount() {
    mounted_ = false;
    if (chipSelect_ < 0 || !GPIO_IS_VALID_OUTPUT_GPIO(chipSelect_)) return Status::BadArg;
    // Arduino SD.begin() calls SPI.begin() with default pins on an idle bus.
    if (!spi_.bus()) return Status::NotMounted;
    SD.end();
    mounted_ = SD.begin(chipSelect_, spi_) && SD.cardType() != CARD_NONE;
    if (!mounted_) SD.end();
    return mounted_ ? Status::Ok : Status::NoMedia;
}

Status H2Esp32Sd::size(const std::string& path, uint32_t& bytes) {
    if (!ready()) return Status::NoMedia;
    auto file = SD.open(path.c_str(), FILE_READ);
    if (!file) return Status::NotFound;
    if (file.isDirectory()) return Status::BadArg;
    bytes = file.size();
    return Status::Ok;
}

Status H2Esp32Sd::read(const std::string& path, uint32_t offset, uint8_t* data, size_t length) {
    if (!ready()) return Status::NoMedia;
    auto file = SD.open(path.c_str(), FILE_READ);
    if (!file) return Status::NotFound;
    if (file.isDirectory() || offset > file.size() || length > file.size() - offset) {
        return Status::BadArg;
    }
    if (!file.seek(offset)) return Status::IoFail;
    return file.read(data, length) == length ? Status::Ok : Status::IoFail;
}

Status H2Esp32Sd::append(const std::string& path, const uint8_t* data, size_t length) {
    if (!ready()) return Status::NoMedia;
    auto file = SD.open(path.c_str(), FILE_APPEND);
    if (!file || file.isDirectory()) return Status::IoFail;
    const auto written = file.write(data, length);
    file.flush();
    file.close();
    return written == length ? Status::Ok : Status::IoFail;
}

Status H2Esp32Sd::remove(const std::string& path) {
    if (!ready()) return Status::NoMedia;
    if (!SD.exists(path.c_str())) return Status::NotFound;
    return SD.remove(path.c_str()) ? Status::Ok : Status::IoFail;
}

Status H2Esp32Sd::makeDirectory(const std::string& path) {
    if (!ready()) return Status::NoMedia;
    auto existing = SD.open(path.c_str(), FILE_READ);
    if (existing) return existing.isDirectory() ? Status::Ok : Status::BadArg;
    return SD.mkdir(path.c_str()) ? Status::Ok : Status::IoFail;
}

Status H2Esp32Sd::publishNew(const std::string& stage, const std::string& path) {
    if (!ready()) return Status::NoMedia;
    if (SD.exists(path.c_str())) return Status::BadArg;
    return SD.rename(stage.c_str(), path.c_str()) ? Status::Ok : Status::IoFail;
}

}  // namespace amuslate
#endif
