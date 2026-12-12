#pragma once

#include "amuslate/h2_protected_pin.h"
#include "amuslate/h2_device_ownership.h"

#ifdef ARDUINO_ARCH_ESP32
namespace amuslate {

// Opens only the provisioned encrypted PIN partition and existing NVS keys.
class H2Esp32PinStore final : public IH2ProtectedPinPlatform, public IH2DeviceVault {
public:
    Status begin();
    Status read(const std::string& account, std::array<uint8_t, kH2ProtectedPinBytes>& record) override;
    Status write(const std::string& account,
                 const std::array<uint8_t, kH2ProtectedPinBytes>& record) override;
    Status erase(const std::string& account) override;
    Status randomSalt(uint8_t* salt) override;
    Status derivePin(std::string_view pin, const uint8_t* salt, uint8_t* digest) override;
    Status loadDevice(H2DeviceBinding& binding) override;
    Status saveDevice(const H2DeviceBinding& binding) override;
    Status eraseDevice() override;

private:
    bool ready_ = false;
};

}  // namespace amuslate
#endif
