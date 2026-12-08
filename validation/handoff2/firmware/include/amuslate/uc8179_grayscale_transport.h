#pragma once

#include "amuslate_hal.h"

namespace amuslate::hal {

// The setup callback supplies the panel-specific power settings and waveform.
// It runs after reset and receives the raw command/data transport.
class Uc8179GrayscaleTransport final : public SpiTransport {
public:
    using PanelSetup = bool (*)(SpiTransport&);
    Uc8179GrayscaleTransport(SpiTransport& bus, PanelSetup setup) : bus_(bus), setup_(setup) {}

    bool begin(int cs, int dc, int rst, int busy) override;
    bool writeCommand(uint8_t command) override;
    bool writeData(const uint8_t* data, size_t len) override;
    bool usesSequentialGrayscalePlanes() const override { return true; }
    bool initializeSequentialGrayscalePanel() override;
    bool beginSequentialGrayscalePlane(uint8_t plane) override;
    void abortSequentialGrayscaleFrame() override;
    bool waitBusy(uint32_t timeoutMs) override;
    void hardwareReset(int rst) override;

private:
    enum class Phase { Idle, Msb, Lsb, Refreshing };

    SpiTransport& bus_;
    const PanelSetup setup_;
    Phase phase_ = Phase::Idle;
    size_t remaining_ = 0;
    bool started_ = false;
    bool configured_ = false;
};

}  // namespace amuslate::hal
