#include "amuslate/h2_esp32_sd.h"
#include <SD.h>
#include <cassert>
#include <cstdio>

int main() {
    using amuslate::H2Esp32Sd;
    using amuslate::Status;
    SPIClass spi;
    H2Esp32Sd sd(spi, 13);
    assert(sd.mount() == Status::NotMounted);
    assert(SD.begins == 0 && SD.ends == 0 && spi.defaultBegins == 0);

    spi.started = true;  // The application initialized explicit pins.
    H2Esp32Sd invalid(spi, 35);
    assert(invalid.mount() == Status::BadArg);
    assert(SD.begins == 0 && SD.ends == 0);
    assert(sd.mount() == Status::NoMedia);
    assert(SD.begins == 1 && SD.ends == 2 && SD.lastCs == 13);

    SD.present = true;
    assert(sd.mount() == Status::Ok);
    assert(SD.begins == 2 && SD.ends == 3 && spi.defaultBegins == 0);
    uint32_t bytes = 0;
    assert(sd.size("/missing", bytes) == Status::NotFound && SD.openCalls == 1);
    spi.started = false;
    assert(sd.size("/missing", bytes) == Status::NoMedia && SD.openCalls == 1);
    assert(sd.mount() == Status::NotMounted && SD.begins == 2 && SD.ends == 3);
    spi.started = true;
    assert(sd.mount() == Status::Ok);
    assert(SD.begins == 3 && SD.ends == 4 && spi.defaultBegins == 0);
    std::puts("H2_ESP32_SD_EXPLICIT_BUS_PASS");
}
