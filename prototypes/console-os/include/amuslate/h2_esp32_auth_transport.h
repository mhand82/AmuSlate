#pragma once

#include "amuslate/h2_supabase_auth.h"
#include "amuslate/h3_device_checkin.h"

#ifdef ARDUINO_ARCH_ESP32
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
namespace amuslate {

class H2Esp32AuthTransport final : public IH2AuthTransport, public IH3CheckinTransport {
public:
    // The configured PEM CA must outlive the transport.
    explicit H2Esp32AuthTransport(const char* trustedCaPem);
    // Call with authenticated/provisioned UTC only, never raw SNTP or RTC.
    bool installTrustedTime(uint64_t epochSec);
    bool bootstrapClock(std::string_view projectRef, const char* publishableKey, const char* clockPublicKey);
    uint64_t trustedEpochSec() const override;
    bool hasTrustedClock() const;
    void serviceMatchConnection(bool active);
    int request(H2AuthRequest method, const std::string& url, const std::string& publishableKey,
                std::string_view bearer, size_t responseLimit, std::string& response) override;
    int postJson(const std::string& url, const std::string& publishableKey,
                 std::string_view bearer, const std::string& body,
                 size_t responseLimit, std::string& response) override;
    int postDeviceCheckin(const std::string& url, const std::string& publishableKey,
                 std::string_view deviceToken, const std::string& body,
                 size_t responseLimit, std::string& response) override;

private:
    int perform(const std::string& url, const std::string& publishableKey,
                std::string_view bearer, bool get, const std::string* body,
                size_t responseLimit, std::string& response, std::string_view deviceToken = {});
    WiFiClientSecure matchTls_;
    HTTPClient matchHttp_;
    std::string matchOrigin_;
    uint32_t matchLastUsed_ = 0;
    const char* caPem_;
    uint64_t epochAnchor_ = 0;
    int64_t monotonicAnchor_ = 0;
};

}  // namespace amuslate
#endif
