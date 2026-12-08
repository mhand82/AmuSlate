#include "amuslate/esp32_display_spi.h"

#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>
#include <driver/gpio.h>

namespace amuslate::hal {
namespace {

bool validOutput(int pin) {
    return pin >= 0 && GPIO_IS_VALID_OUTPUT_GPIO(pin);
}

bool validInput(int pin) {
    return pin >= 0 && GPIO_IS_VALID_GPIO(pin);
}

void outputHigh(int pin) {
    gpio_set_level(static_cast<gpio_num_t>(pin), 1);
    pinMode(pin, OUTPUT);
}

}  // namespace

bool Esp32DisplaySpi::begin(int csPin, int dcPin, int rstPin, int busyPin) {
    if (started_) {
        return csPin == pins_.cs && dcPin == pins_.dc &&
               rstPin == pins_.rst && busyPin == pins_.busy;
    }
    if (bus_.bus() || !validOutput(csPin) || !validOutput(dcPin) ||
        !validOutput(rstPin) || !validInput(busyPin) || !validOutput(config_.sck) ||
        !validOutput(config_.mosi) || (config_.miso != -1 && !validInput(config_.miso)) ||
        config_.clockHz == 0 || config_.resetLowMs == 0 || config_.resetSettleMs == 0) {
        return false;
    }
    const std::array<int, 7> gpios{csPin, dcPin, rstPin, busyPin, config_.sck, config_.mosi, config_.miso};
    for (size_t i = 0; i < gpios.size(); ++i) {
        for (size_t j = 0; j < i; ++j) {
            if (gpios[i] == gpios[j]) return false;
        }
    }

    outputHigh(csPin);
    outputHigh(dcPin);
    outputHigh(rstPin);
    pinMode(busyPin, INPUT);
    bus_.begin(config_.sck, config_.miso, config_.mosi, csPin);
    if (!bus_.bus()) return false;
    bus_.setHwCs(false);
    pins_ = {csPin, dcPin, rstPin, busyPin};
    started_ = true;
    return true;
}

bool Esp32DisplaySpi::transfer(bool dataMode, const uint8_t* data, size_t len) {
    constexpr size_t kMaxBytes = config::kDisplayWidth * config::kDisplayHeight / 8;
    if (!started_ || !data || len == 0 || len > kMaxBytes) return false;
    bus_.beginTransaction(SPISettings(config_.clockHz, MSBFIRST, SPI_MODE0));
    digitalWrite(pins_.dc, dataMode ? HIGH : LOW);
    digitalWrite(pins_.cs, LOW);
    bus_.writeBytes(data, static_cast<uint32_t>(len));
    digitalWrite(pins_.cs, HIGH);
    bus_.endTransaction();
    return true;
}

bool Esp32DisplaySpi::writeCommand(uint8_t command) {
    return transfer(false, &command, 1);
}

bool Esp32DisplaySpi::writeData(const uint8_t* data, size_t len) {
    return transfer(true, data, len);
}

bool Esp32DisplaySpi::waitBusy(uint32_t timeoutMs) {
    if (!started_) return false;
    const uint32_t start = millis();
    const int busyLevel = config_.busyActiveHigh ? HIGH : LOW;
    while (digitalRead(pins_.busy) == busyLevel) {
        if (static_cast<uint32_t>(millis() - start) >= timeoutMs) return false;
        delay(1);
    }
    return true;
}

void Esp32DisplaySpi::hardwareReset(int rstPin) {
    if (!started_ || rstPin != pins_.rst) return;
    digitalWrite(rstPin, LOW);
    delay(config_.resetLowMs);
    digitalWrite(rstPin, HIGH);
    delay(config_.resetSettleMs);
}

}  // namespace amuslate::hal
#endif
