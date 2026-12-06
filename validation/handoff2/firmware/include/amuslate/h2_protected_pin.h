#pragma once

#include "amuslate/h2_pin_retry.h"

namespace amuslate {

inline constexpr size_t kH2PinSaltBytes = 16;
inline constexpr size_t kH2PinDigestBytes = 32;
inline constexpr size_t kH2ProtectedPinBytes = 89;
inline constexpr unsigned kH2PinPbkdf2Rounds = 600000;

class IH2ProtectedPinPlatform : public IH2AccountCredentialsCleanup {
public:
    virtual ~IH2ProtectedPinPlatform() = default;
    virtual Status read(const std::string& account, std::array<uint8_t, kH2ProtectedPinBytes>& record) = 0;
    virtual Status write(const std::string& account,
                         const std::array<uint8_t, kH2ProtectedPinBytes>& record) = 0;
    virtual Status erase(const std::string& account) = 0;
    Status eraseAccountCredentials(const std::string& account) override {
        return isH2PlayerAccountId(account) ? erase(account) : Status::Ok;
    }
    virtual Status randomSalt(uint8_t* salt) = 0;
    virtual Status derivePin(std::string_view pin, const uint8_t* salt, uint8_t* digest) = 0;
};

// The verifier and attempt counter share an atomic protected record. Do not
// combine this verification path with the earlier LittleFS retry guard.
class H2ProtectedPin final {
public:
    H2ProtectedPin(IH2Storage& storage, IH2ProtectedPinPlatform& platform)
        : storage_(storage), platform_(platform) {}

    Status enroll(const std::string& account, std::string_view pin, const H2PlayerSession& session);
    Status verify(const std::string& account, std::string_view pin);
    Status erase(const std::string& account, const H2PlayerSession& session);

private:
    Status checkStorage() const;
    IH2Storage& storage_;
    IH2ProtectedPinPlatform& platform_;
};

}  // namespace amuslate
