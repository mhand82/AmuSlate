#pragma once

#include "amuslate/h2_player_session.h"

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
    static constexpr size_t kResponseLimit = 1024;

private:
    H2Kernel& kernel_;
    H2PlayerSession& session_;
    IH2MoveTransport& transport_;
};

}  // namespace amuslate
