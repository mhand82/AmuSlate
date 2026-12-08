#pragma once

#ifdef ARDUINO_ARCH_ESP32
#include "amuslate_hal.h"
#include <SPI.h>

namespace amuslate::hal {

struct Esp32DisplaySpiConfig {
    int sck;
    int mosi;
    int miso;  // -1 for a write-only bus
    uint32_t clockHz;
    bool busyActiveHigh;
    uint32_t resetLowMs;
    uint32_t resetSettleMs;
};

// Bring up the bus once on its owner task. Panel waveform and plane addressing
// belong to a controller-specific layer above these transfers.
class Esp32DisplaySpi : public SpiTransport {
public:
    Esp32DisplaySpi(SPIClass& bus, Esp32DisplaySpiConfig config)
        : bus_(bus), config_(config) {}
    bool begin(int csPin, int dcPin, int rstPin, int busyPin) override;
    bool writeCommand(uint8_t command) override;
    bool writeData(const uint8_t* data, size_t len) override;
    bool waitBusy(uint32_t timeoutMs) override;
    void hardwareReset(int rstPin) override;

private:
    bool transfer(bool dataMode, const uint8_t* data, size_t len);

    SPIClass& bus_;
    const Esp32DisplaySpiConfig config_;
    DisplayPins pins_{};
    bool started_ = false;
};

}  // namespace amuslate::hal
#endif
