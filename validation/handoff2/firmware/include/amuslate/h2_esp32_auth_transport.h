#pragma once

#include "amuslate/h2_supabase_auth.h"

#ifdef ARDUINO_ARCH_ESP32
namespace amuslate {

class H2Esp32AuthTransport final : public IH2AuthTransport {
public:
    // The configured PEM CA must outlive the transport.
    explicit H2Esp32AuthTransport(const char* trustedCaPem);
    // Call with authenticated/provisioned UTC only, never raw SNTP or RTC.
    bool installTrustedTime(uint64_t epochSec);
    uint64_t trustedEpochSec() const override;
    int request(H2AuthRequest method, const std::string& url, const std::string& publishableKey,
                std::string_view bearer, size_t responseLimit, std::string& response) override;
    int postMove(const std::string& url, const std::string& publishableKey,
                 std::string_view bearer, const std::string& body,
                 size_t responseLimit, std::string& response) override;

private:
    int perform(const std::string& url, const std::string& publishableKey,
                std::string_view bearer, bool get, const std::string* body,
                size_t responseLimit, std::string& response);
    const char* caPem_;
    uint64_t epochAnchor_ = 0;
    int64_t monotonicAnchor_ = 0;
};

}  // namespace amuslate
#endif
