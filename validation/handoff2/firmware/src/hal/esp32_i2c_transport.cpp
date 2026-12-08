#include "amuslate/esp32_i2c_transport.h"

#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>
#include <driver/gpio.h>

namespace amuslate::hal {
namespace {
constexpr size_t kMaxRegisterPayload = 30;  // At most 32 bytes with a 16-bit register.
}

bool Esp32I2cTransport::begin(int sda, int scl, uint32_t frequency) {
    if (started_ || sda < 0 || scl < 0 || sda == scl || !GPIO_IS_VALID_OUTPUT_GPIO(sda) ||
        !GPIO_IS_VALID_OUTPUT_GPIO(scl) || frequency == 0) return false;
    started_ = wire_.begin(sda, scl, frequency);
    return started_;
}

bool Esp32I2cTransport::probeAddress(uint8_t addr) {
    if (!started_ || addr > 0x7f) return false;
    wire_.beginTransmission(addr);
    return wire_.endTransmission() == 0;
}

bool Esp32I2cTransport::write(uint8_t addr, uint16_t reg, bool wide,
                              const uint8_t* data, size_t len) {
    if (!started_ || addr > 0x7f || !data || len == 0 || len > kMaxRegisterPayload) return false;
    const uint8_t prefix[] = {static_cast<uint8_t>(reg >> 8), static_cast<uint8_t>(reg)};
    const size_t count = wide ? 2 : 1;
    wire_.beginTransmission(addr);
    const bool buffered = wire_.write(prefix + 2 - count, count) == count &&
                          wire_.write(data, len) == len;
    const auto status = wire_.endTransmission();
    return buffered && status == 0;
}

bool Esp32I2cTransport::read(uint8_t addr, uint16_t reg, bool wide,
                             uint8_t* data, size_t len) {
    if (!started_ || addr > 0x7f || !data || len == 0 || len > kMaxRegisterPayload) return false;
    const uint8_t prefix[] = {static_cast<uint8_t>(reg >> 8), static_cast<uint8_t>(reg)};
    const size_t count = wide ? 2 : 1;
    wire_.beginTransmission(addr);
    if (wire_.write(prefix + 2 - count, count) != count) {
        wire_.endTransmission();
        return false;
    }
    if (wire_.endTransmission(false) != 0 ||
        wire_.requestFrom(addr, len, true) != len ||
        wire_.available() != static_cast<int>(len)) return false;
    for (size_t i = 0; i < len; ++i) data[i] = static_cast<uint8_t>(wire_.read());
    return true;
}

bool Esp32I2cTransport::writeReg(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) {
    return write(addr, reg, false, data, len);
}
bool Esp32I2cTransport::readReg(uint8_t addr, uint8_t reg, uint8_t* data, size_t len) {
    return read(addr, reg, false, data, len);
}
bool Esp32I2cTransport::writeReg16(uint8_t addr, uint16_t reg, const uint8_t* data, size_t len) {
    return write(addr, reg, true, data, len);
}
bool Esp32I2cTransport::readReg16(uint8_t addr, uint16_t reg, uint8_t* data, size_t len) {
    return read(addr, reg, true, data, len);
}

void Esp32I2cTransport::setPinLevel(int pin, bool high) {
    if (pin < 0 || !GPIO_IS_VALID_OUTPUT_GPIO(pin)) return;
    gpio_set_level(static_cast<gpio_num_t>(pin), high);
    pinMode(pin, OUTPUT);
}
void Esp32I2cTransport::setPinInput(int pin) {
    if (pin >= 0 && GPIO_IS_VALID_GPIO(pin)) pinMode(pin, INPUT);
}
bool Esp32I2cTransport::readPinLevel(int pin) const {
    return pin >= 0 && GPIO_IS_VALID_GPIO(pin) && digitalRead(pin) == HIGH;
}
void Esp32I2cTransport::delayMs(uint32_t ms) {
    delay(ms);
}

}  // namespace amuslate::hal
#endif
