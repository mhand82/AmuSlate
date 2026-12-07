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

}  // namespace amuslate
