#pragma once

#include "amuslate/h2_auth_kernel.h"

#include <array>
#include <string_view>

namespace amuslate {

bool isH2PlayerAccountId(std::string_view account);

struct H2VerifiedPlayer {
    std::string accountId;
    uint64_t expiresAt = 0;
};

class IH2PlayerAuth {
public:
    virtual ~IH2PlayerAuth() = default;
    // Return Ok only after verifying a human credential against the configured
    // issuer and audience. The identity and expiry must come from verified data.
    virtual Status verifyPlayer(std::string_view credential, H2VerifiedPlayer& player) = 0;
    virtual Status revokePlayer(std::string_view credential) = 0;
    // Return zero when a trusted wall clock is unavailable.
    virtual uint64_t trustedEpochSec() const = 0;
};

class IH2EmailCodeAuth {
public:
    virtual ~IH2EmailCodeAuth() = default;
    virtual Status requestEmailCode(std::string_view email) = 0;
    virtual Status exchangeEmailCode(std::string_view email, std::string_view code,
                                     std::string& bearer) = 0;
};

// Single owner task. Player credentials are held in RAM until sleep, sign-out
// or destruction. A fresh verified sign-in is required after sleep.
class H2PlayerSession final : public IH2KernelSession {
public:
    H2PlayerSession(IH2Storage& storage, IH2PlayerAuth& auth);
    ~H2PlayerSession() override;
    H2PlayerSession(const H2PlayerSession&) = delete;
    H2PlayerSession& operator=(const H2PlayerSession&) = delete;

    Status signIn(std::string_view credential);
    std::string verifiedAccount() const;
    void invalidatePlayer();

    bool canAccess(const std::string& account) const override;
    bool isGuestSession() const override;
    Status onWake(uint64_t nowSec) override;
    Status onSleep() override;
    Status switchAccount(const std::string& account, bool guest, const std::string& pin,
                         uint64_t nowSec, bool failIo) override;
    Status logout(bool keepSaves, bool failIo) override;

private:
    friend class H2MoveSync;
    friend class H2DeviceOwnership;
    friend class H2Esp32Console;
    void clearSession();
    bool trustedTime(uint64_t now) const;

    IH2Storage& storage_;
    IH2PlayerAuth& auth_;
    std::array<char, kMaxJwtLen> credential_{};
    size_t credentialSize_ = 0;
    std::string account_;
    uint64_t expiresAt_ = 0;
    mutable uint64_t lastTrustedTime_ = 0;
    mutable bool playerLocked_ = false;
    bool guest_ = false;
};

}  // namespace amuslate
