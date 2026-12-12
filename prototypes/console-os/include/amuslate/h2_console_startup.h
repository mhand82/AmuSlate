#pragma once

#include "amuslate/h2_player_session.h"

namespace amuslate {

class H2ProtectedPin;

enum class H2ConsoleSessionState { Locked, Guest, Player };

// Run on the storage owner task. The caller owns and clears the input bearer.
class H2ConsoleStartup {
public:
    H2ConsoleStartup(H2Kernel& kernel, H2PlayerSession& session)
        : kernel_(kernel), session_(session) {}

    BootReport startGuest(const RtcResume* rtc = nullptr);
    BootReport signIn(std::string_view credential, const RtcResume* rtc = nullptr);
    // Consumes the UI's mutable credential buffer on success or failure.
    BootReport submitPlayerCredential(std::string& credential, const RtcResume* rtc = nullptr);
    Status requestEmailCode(IH2EmailCodeAuth& auth, std::string_view email);
    // Consumes the mutable code buffer on success or failure.
    BootReport submitEmailCode(IH2EmailCodeAuth& auth, std::string_view email,
                               std::string& code, const RtcResume* rtc = nullptr);
    Status enrollPin(H2ProtectedPin* protectedPin, std::string& pin);
    Status removePin(H2ProtectedPin* protectedPin);
    Status signOut();
    H2ConsoleSessionState state() const;

private:
    H2Kernel& kernel_;
    H2PlayerSession& session_;
};

}  // namespace amuslate
