#pragma once

#ifdef ARDUINO_ARCH_ESP32
#include "amuslate/h2_console_startup.h"
#include "amuslate/h2_esp32_auth_transport.h"

namespace amuslate {

// Construct once on the storage owner task. The provisioned CA must outlive
// the console. The UI owns the bearer buffer and clears it after signIn.
class H2Esp32Console {
public:
    H2Esp32Console(IH2Storage& storage, const char* trustedCaPem,
                   std::string_view projectRef, std::string_view publishableKey)
        : transport_(trustedCaPem), auth_(transport_, projectRef, publishableKey),
          session_(storage, auth_), kernel_(storage, session_), startup_(kernel_, session_) {}

    bool installTrustedTime(uint64_t epochSec) {
        return transport_.installTrustedTime(epochSec);
    }
    BootReport startGuest(const RtcResume* rtc = nullptr) {
        return startup_.startGuest(rtc);
    }
    BootReport signIn(std::string_view bearer, const RtcResume* rtc = nullptr) {
        return startup_.signIn(bearer, rtc);
    }
    Status requestEmailCode(std::string_view email) {
        if (startup_.state() == H2ConsoleSessionState::Player) return Status::AuthRequired;
        return auth_.requestEmailCode(email);
    }
    BootReport submitEmailCode(std::string_view email, std::string& code,
                               const RtcResume* rtc = nullptr) {
        BootReport report;
        std::string bearer;
        report.code = startup_.state() == H2ConsoleSessionState::Player ? Status::AuthRequired
            : auth_.exchangeEmailCode(email, code, bearer);
        volatile char* bytes = code.data();
        for (size_t i = 0; i < code.size(); ++i) bytes[i] = 0;
        code.clear();
        return report.code == Status::Ok ? startup_.submitPlayerCredential(bearer, rtc) : report;
    }
    H2Kernel& kernel() { return kernel_; }
    H2ConsoleStartup& sessionControls() { return startup_; }

private:
    H2Esp32AuthTransport transport_;
    H2SupabaseAuth auth_;
    H2PlayerSession session_;
    H2Kernel kernel_;
    H2ConsoleStartup startup_;
};

}  // namespace amuslate
#endif
