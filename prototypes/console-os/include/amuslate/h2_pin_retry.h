#pragma once

#include "amuslate/h2_durable_files.h"
#include "amuslate/h2_player_session.h"

namespace amuslate {

bool isH2PinDigits(std::string_view pin);

class IH2PinMatcher {
public:
    virtual ~IH2PinMatcher() = default;
    // Compare the submitted PIN against a protected, account-bound verifier.
    // Accept the original digits only and report storage and crypto failures.
    virtual Status matchPin(const std::string& account, std::string_view pin) = 0;
};

// Serialized with Handoff 2 storage, including OTA and account cleanup.
// This guard owns retry state. It neither enrolls PINs nor unlocks sessions.
class H2PinRetryGuard final {
public:
    static constexpr uint8_t kAttempts = 5;
    H2PinRetryGuard(H2DurableFiles& files, IH2Storage& storage)
        : files_(files), storage_(storage) {}

    Status resetAfterVerifiedSignIn(const std::string& account, const H2PlayerSession& session);
    Status verifyPin(const std::string& account, std::string_view pin, IH2PinMatcher& matcher);

private:
    Status load(const std::string& account, uint8_t& remaining);
    Status save(const std::string& account, uint8_t remaining);
    H2DurableFiles& files_;
    IH2Storage& storage_;
};

}  // namespace amuslate
