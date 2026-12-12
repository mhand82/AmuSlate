#include "amuslate/h2_console_startup.h"
#include "amuslate/h2_memory_diagnostics.h"
#include "amuslate/h2_protected_pin.h"

namespace amuslate {
namespace {

struct ClearInput {
    std::string& value;
    ~ClearInput() {
        volatile char* bytes = value.data();
        for (size_t i = 0; i < value.size(); ++i) bytes[i] = 0;
        value.clear();
    }
};

}  // namespace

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
    const ClearInput clear{credential};
    return signIn(credential, rtc);
}

Status H2ConsoleStartup::requestEmailCode(IH2EmailCodeAuth& auth, std::string_view email) {
    if (state() == H2ConsoleSessionState::Player) return Status::AuthRequired;
    return auth.requestEmailCode(email);
}

BootReport H2ConsoleStartup::submitEmailCode(IH2EmailCodeAuth& auth, std::string_view email,
                                             std::string& code, const RtcResume* rtc) {
    [[maybe_unused]] const H2MemoryDiagnostics memory("email_code_signin");
    BootReport report;
    std::string bearer;
    const ClearInput clearBearer{bearer};
    {
        const ClearInput clearCode{code};
        report.code = state() == H2ConsoleSessionState::Player
            ? Status::AuthRequired : auth.exchangeEmailCode(email, code, bearer);
    }
    if (report.code != Status::Ok) return report;
    return signIn(bearer, rtc);
}

Status H2ConsoleStartup::enrollPin(H2ProtectedPin* protectedPin, std::string& pin) {
    const ClearInput clear{pin};
    if (state() != H2ConsoleSessionState::Player) return Status::AuthRequired;
    if (!protectedPin) return Status::NotMounted;
    return protectedPin->enroll(session_.verifiedAccount(), pin, session_);
}

Status H2ConsoleStartup::removePin(H2ProtectedPin* protectedPin) {
    if (state() != H2ConsoleSessionState::Player) return Status::AuthRequired;
    if (!protectedPin) return Status::NotMounted;
    return protectedPin->erase(session_.verifiedAccount(), session_);
}

Status H2ConsoleStartup::signOut() {
    return kernel_.logoutUser();
}

H2ConsoleSessionState H2ConsoleStartup::state() const {
    if (!kernel_.playable()) return H2ConsoleSessionState::Locked;
    return session_.isGuestSession() ? H2ConsoleSessionState::Guest : H2ConsoleSessionState::Player;
}

}  // namespace amuslate
