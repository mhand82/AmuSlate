#pragma once

#ifdef ARDUINO_ARCH_ESP32
#include "amuslate_hal.h"
#include <Wire.h>

namespace amuslate::hal {

// Use on the task that owns the I2C bus. Board wiring is supplied by the caller.
class Esp32I2cTransport final : public I2cTransport {
public:
    explicit Esp32I2cTransport(TwoWire& wire) : wire_(wire) {}
    bool begin(int sda, int scl, uint32_t frequency = 100000U);
    bool probeAddress(uint8_t addr) override;
    bool writeReg(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) override;
    bool readReg(uint8_t addr, uint8_t reg, uint8_t* data, size_t len) override;
    bool writeReg16(uint8_t addr, uint16_t reg, const uint8_t* data, size_t len) override;
    bool readReg16(uint8_t addr, uint16_t reg, uint8_t* data, size_t len) override;
    void setPinLevel(int pin, bool high) override;
    void setPinInput(int pin) override;
    bool readPinLevel(int pin) const override;
    void delayMs(uint32_t ms) override;

private:
    bool write(uint8_t addr, uint16_t reg, bool wide, const uint8_t* data, size_t len);
    bool read(uint8_t addr, uint16_t reg, bool wide, uint8_t* data, size_t len);
    TwoWire& wire_;
    bool started_ = false;
};

}  // namespace amuslate::hal
#endif
