#pragma once

#include "amuslate/h2_player_session.h"

#include <optional>

namespace amuslate {

class IH2MoveTransport {
public:
    virtual ~IH2MoveTransport() = default;
    virtual int submitMove(std::string_view bearer, const std::string& body,
                           std::string& response) = 0;
};

class H2MoveSync final {
public:
    H2MoveSync(H2Kernel& kernel, H2PlayerSession& session, IH2MoveTransport& transport)
        : kernel_(kernel), session_(session), transport_(transport) {}
    Status sendNext(const std::string& match);
    Status sendNext(const std::string& actor, const std::string& match);
    // An empty result means the active match is between attempts.
    std::optional<Status> poll(const std::string& match, uint32_t nowMs);
    static constexpr size_t kResponseLimit = 1024;

private:
    H2Kernel& kernel_;
    H2PlayerSession& session_;
    IH2MoveTransport& transport_;
    std::string scheduledAccount_;
    std::string scheduledMatch_;
    uint32_t lastAttemptMs_ = 0;
    uint32_t delayMs_ = 0;
    uint32_t retryMs_ = 1000;
};

}  // namespace amuslate
