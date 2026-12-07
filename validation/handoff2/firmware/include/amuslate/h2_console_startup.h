#pragma once

#include "amuslate/h2_player_session.h"

namespace amuslate {

// Run on the storage owner task. The caller owns and clears the input bearer.
class H2ConsoleStartup {
public:
    H2ConsoleStartup(H2Kernel& kernel, H2PlayerSession& session)
        : kernel_(kernel), session_(session) {}

    BootReport startGuest(const RtcResume* rtc = nullptr);
    BootReport signIn(std::string_view credential, const RtcResume* rtc = nullptr);

private:
    H2Kernel& kernel_;
    H2PlayerSession& session_;
};

}  // namespace amuslate
