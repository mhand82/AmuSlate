#pragma once

#include "amuslate/h2_player_session.h"

namespace amuslate {

enum class H2AuthRequest { GetUser, LogoutLocal };

class IH2AuthTransport {
public:
    virtual ~IH2AuthTransport() = default;
    // TLS must authenticate the requested host. Return a negative value on
    // transport error and bound the response while receiving it.
    virtual int request(H2AuthRequest method, const std::string& url,
                        const std::string& publishableKey, std::string_view bearer,
                        size_t responseLimit, std::string& response) = 0;
    virtual uint64_t trustedEpochSec() const = 0;
};

class H2SupabaseAuth final : public IH2PlayerAuth {
public:
    H2SupabaseAuth(IH2AuthTransport& transport, std::string_view projectRef,
                   std::string_view publishableKey);
    Status verifyPlayer(std::string_view credential, H2VerifiedPlayer& player) override;
    Status revokePlayer(std::string_view credential) override;
    uint64_t trustedEpochSec() const override;

private:
    IH2AuthTransport& transport_;
    std::string issuer_;
    std::string publishableKey_;
};

}  // namespace amuslate
