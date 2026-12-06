#pragma once
#include <cstddef>
#include <cstdint>
#include "amuslate_config.h"

namespace amuslate::net {

enum class AuthState : uint8_t {
    LockedUnauthenticated = 0,
    Authenticated,
    RefreshRequired,
    Revoked
};

enum class NetStatus : uint8_t {
    Ok = 0,
    Unauthenticated,
    CredentialTooLarge,
    TransportError,
    HttpError,
    VersionConflict,
    AccountMismatch,
    InvalidResponse
};

struct PlayerSessionCredentials {
    char accountId[config::kMaxAccountIdChars]{};
    char accessJwt[config::kMaxAccessJwtChars]{};
    char refreshToken[config::kMaxRefreshTokenChars]{};
    AuthState state{AuthState::LockedUnauthenticated};
};

struct DeviceIdentity {
    char deviceId[64]{};
    bool provisioned{false};
};

struct QuitMatchRequest {
    const char* accountId{nullptr};
    const char* matchId{nullptr};
    const char* actionId{nullptr};
    uint32_t expectedMatchVersion{0U};
    bool endForEveryone{false};
};

struct ActionAckResponse {
    NetStatus status{NetStatus::TransportError};
    bool authoritativeAck{false};
    uint32_t authoritativeVersion{0U};
};

// Shared network & auth contract (concrete transport implemented in Handoff 3).
class NetworkAdapter {
public:
    virtual ~NetworkAdapter() = default;

    virtual NetStatus setPlayerCredentials(const char* accountId,
                                           const char* accessJwt,
                                           const char* refreshToken) = 0;
    virtual void clearPlayerCredentials() noexcept = 0;
    virtual AuthState authState() const noexcept = 0;

    virtual NetStatus beginWakeSync(const char* accountId, const DeviceIdentity& device) = 0;
    virtual NetStatus endWakeSync() = 0;
    virtual NetStatus refreshAuthToken() = 0;
    virtual NetStatus fetchAuthoritativeMatchState(const char* accountId, const char* matchId,
                                                 uint32_t& outServerVersion) = 0;
    virtual ActionAckResponse quitMatch(const QuitMatchRequest& req) = 0;
    virtual NetStatus deviceCheckIn(const DeviceIdentity& device) = 0;
};

} // namespace amuslate::net
