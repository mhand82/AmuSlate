#include "amuslate/h2_console_startup.h"

namespace amuslate {

BootReport H2ConsoleStartup::startGuest(const RtcResume* rtc) {
    BootReport report;
    // A denied transition must leave an existing player session alone.
    report.code = session_.switchAccount("guest", true, "", 0, false);
    if (report.code != Status::Ok) return report;
    return kernel_.boot("guest", rtc, 0);
}

BootReport H2ConsoleStartup::signIn(std::string_view credential, const RtcResume* rtc) {
    BootReport report;
    report.code = session_.signIn(credential);
    if (report.code != Status::Ok) return report;

    const auto account = session_.verifiedAccount();
    if (account.empty()) {
        report.code = Status::AuthRequired;
    } else {
        report = kernel_.boot(account, rtc, 0);
    }
    if (!report.canPlay) session_.invalidatePlayer();
    return report;
}

BootReport H2ConsoleStartup::submitPlayerCredential(std::string& credential, const RtcResume* rtc) {
    struct ClearCredential {
        std::string& value;
        ~ClearCredential() {
            volatile char* bytes = value.data();
            for (size_t i = 0; i < value.size(); ++i) bytes[i] = 0;
            value.clear();
        }
    } clear{credential};
    return signIn(credential, rtc);
}

Status H2ConsoleStartup::signOut() {
    return kernel_.logoutUser();
}

H2ConsoleSessionState H2ConsoleStartup::state() const {
    if (!kernel_.playable()) return H2ConsoleSessionState::Locked;
    return session_.isGuestSession() ? H2ConsoleSessionState::Guest : H2ConsoleSessionState::Player;
}

}  // namespace amuslate
