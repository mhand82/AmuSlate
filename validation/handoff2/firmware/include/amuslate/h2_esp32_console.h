#pragma once

#ifdef ARDUINO_ARCH_ESP32
#include "amuslate/h2_console_startup.h"
#include "amuslate/h2_esp32_auth_transport.h"
#include "amuslate/h2_protected_pin.h"

namespace amuslate {

struct H2ReviewedRpcOptions {
    bool moves = false;
    bool deviceRevocation = false;
    bool deviceTransfer = false;
    bool claimRecovery = false;
};

// Construct once on the storage owner task. The provisioned CA must outlive
// the console. The UI owns the bearer buffer and clears it after signIn.
class H2Esp32Console {
public:
    H2Esp32Console(IH2Storage& storage, const char* trustedCaPem,
                   std::string_view projectRef, std::string_view publishableKey,
                   H2ReviewedRpcOptions reviewed = {}, IH2DeviceVault* deviceVault = nullptr,
                   IH2ProtectedPinPlatform* pinPlatform = nullptr)
        : transport_(trustedCaPem),
          auth_(transport_, projectRef, publishableKey, reviewed.moves,
                reviewed.deviceRevocation, reviewed.deviceTransfer, reviewed.claimRecovery),
          session_(storage, auth_), kernel_(storage, session_), startup_(kernel_, session_),
          moveSync_(kernel_, session_, auth_), reviewedMovesEnabled_(reviewed.moves) {
        if (deviceVault) deviceOwnership_.emplace(session_, *deviceVault, auth_);
        if (pinPlatform) protectedPin_.emplace(storage, *pinPlatform);
    }

    H2Esp32Console(IH2Storage& storage, const char* trustedCaPem,
                   std::string_view projectRef, std::string_view publishableKey,
                   bool enableReviewedMoveRpc)
        : H2Esp32Console(storage, trustedCaPem, projectRef, publishableKey,
                         H2ReviewedRpcOptions{enableReviewedMoveRpc, false, false}) {}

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
    Status enrollPin(std::string& pin) {
        return startup_.enrollPin(protectedPin_ ? &*protectedPin_ : nullptr, pin);
    }
    Status removePin() {
        return startup_.removePin(protectedPin_ ? &*protectedPin_ : nullptr);
    }
    H2DeviceOwnership* deviceControls() {
        return deviceOwnership_ ? &*deviceOwnership_ : nullptr;
    }
    // Call once per scheduled attempt on the storage owner task.
    Status sendNextMove(const std::string& match) { return moveSync_.sendNext(match); }
    std::optional<Status> pollMoveSync(const std::string& match, uint32_t nowMs) {
        if (!reviewedMovesEnabled_) return std::nullopt;
        return moveSync_.poll(match, nowMs);
    }

private:
    H2Esp32AuthTransport transport_;
    H2SupabaseAuth auth_;
    H2PlayerSession session_;
    H2Kernel kernel_;
    H2ConsoleStartup startup_;
    H2MoveSync moveSync_;
    const bool reviewedMovesEnabled_;
    std::optional<H2DeviceOwnership> deviceOwnership_;
    std::optional<H2ProtectedPin> protectedPin_;
};

}  // namespace amuslate
#endif
