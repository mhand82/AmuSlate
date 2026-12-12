#pragma once

#ifdef ARDUINO_ARCH_ESP32
#include "amuslate/h2_console_startup.h"
#include "amuslate/h2_esp32_auth_transport.h"
#include "amuslate/h2_protected_pin.h"
#include "amuslate/h2_sign_in_screen.h"
#include "amuslate/h3_heartbeat_queue.h"

namespace amuslate {

struct H2ReviewedRpcOptions {
    bool moves = false;
    bool deviceRevocation = false;
    bool deviceTransfer = false;
    bool claimRecovery = false;
    bool deviceCheckin = false;
};

// Construct once on the storage owner task. The provisioned CA must outlive
// the console. The UI owns the bearer buffer and clears it after signIn.
class H2Esp32Console {
public:
    H2Esp32Console(IH2Storage& storage, const char* trustedCaPem,
                   std::string_view projectRef, std::string_view publishableKey,
                   H2ReviewedRpcOptions reviewed = {}, IH2DeviceVault* deviceVault = nullptr,
                   IH2ProtectedPinPlatform* pinPlatform = nullptr)
        : storage_(storage), transport_(trustedCaPem),
          auth_(transport_, projectRef, publishableKey, reviewed.moves,
                reviewed.deviceRevocation, reviewed.deviceTransfer, reviewed.claimRecovery),
          session_(storage, auth_), kernel_(storage, session_), startup_(kernel_, session_),
          moveSync_(kernel_, session_, auth_), reviewedMovesEnabled_(reviewed.moves) {
        if (deviceVault) deviceOwnership_.emplace(session_, *deviceVault, auth_);
        if (deviceVault && reviewed.deviceCheckin)
            checkin_.emplace(CheckinConfig{deviceVault, std::string(projectRef), std::string(publishableKey)});
        if (pinPlatform) protectedPin_.emplace(storage, *pinPlatform);
    }

    H2Esp32Console(IH2Storage& storage, const char* trustedCaPem,
                   std::string_view projectRef, std::string_view publishableKey,
                   bool enableReviewedMoveRpc)
        : H2Esp32Console(storage, trustedCaPem, projectRef, publishableKey,
                         H2ReviewedRpcOptions{enableReviewedMoveRpc, false, false}) {}

    void serviceMatchConnection(bool active) { transport_.serviceMatchConnection(active); }
    bool installTrustedTime(uint64_t epochSec) {
        return transport_.installTrustedTime(epochSec);
    }
    bool bootstrapClock(std::string_view projectRef, const char* publishableKey, const char* clockPublicKey) {
        return transport_.bootstrapClock(projectRef, publishableKey, clockPublicKey);
    }
    int pairingRequest(std::string_view projectRef, const char* publishableKey,
                       const std::string& request, std::string& response) {
        return transport_.postJson("https://" + std::string(projectRef) +
            ".supabase.co/functions/v1/console-pair", publishableKey, {}, request, 1152, response);
    }
    BootReport startGuest(const RtcResume* rtc = nullptr) {
        return startup_.startGuest(rtc);
    }
    BootReport signIn(std::string_view bearer, const RtcResume* rtc = nullptr) {
        return startup_.signIn(bearer, rtc);
    }
    Status requestEmailCode(std::string_view email) {
        return startup_.requestEmailCode(auth_, email);
    }
    BootReport submitEmailCode(std::string_view email, std::string& code,
                               const RtcResume* rtc = nullptr) {
        return startup_.submitEmailCode(auth_, email, code, rtc);
    }
    H2Kernel& kernel() { return kernel_; }
    H2ConsoleStartup& sessionControls() { return startup_; }
    H2SignInScreen createSignInScreen() { return H2SignInScreen(startup_, auth_); }
    std::string playerAccount() const { return session_.verifiedAccount(); }
    Status requestTicTacToeAssignment(bool cancel, bool newMatch, std::string& match) {
        match.clear();
        const auto bearer = playerBearer();
        return bearer.empty() ? Status::AuthRequired :
            auth_.requestTicTacToeAssignment(bearer, cancel, newMatch, match);
    }
    Status readTicTacToeBoard(const std::string& match, H2TicTacToeBoard& snapshot) {
        const auto bearer = playerBearer();
        return bearer.empty() ? Status::AuthRequired : auth_.readTicTacToeBoard(bearer, match, snapshot);
    }
    Status enrollPin(std::string& pin) {
        return startup_.enrollPin(protectedPin_ ? &*protectedPin_ : nullptr, pin);
    }
    Status removePin() {
        return startup_.removePin(protectedPin_ ? &*protectedPin_ : nullptr);
    }
    H2DeviceOwnership* deviceControls() {
        return deviceOwnership_ ? &*deviceOwnership_ : nullptr;
    }
    Status sendDeviceCheckin(const std::string& savedBody, H3CheckinReceipt& receipt) {
        if (!checkin_) return Status::AuthRequired;
        return sendH3Checkin(*checkin_->vault, transport_, checkin_->projectRef,
                             checkin_->publishableKey, savedBody, receipt);
    }
    Status queueDeviceHeartbeat(H2DurableFiles& files, std::string_view submissionId,
                                std::string_view observedAt, std::optional<unsigned> batteryPercent) {
        if (!checkin_) return Status::AuthRequired;
        return H3HeartbeatQueue(files, *checkin_->vault).enqueue(submissionId, observedAt, batteryPercent);
    }
    Status sendQueuedDeviceHeartbeat(H2DurableFiles& files, H3CheckinReceipt& receipt) {
        if (!checkin_) return Status::AuthRequired;
        return H3HeartbeatQueue(files, *checkin_->vault).sendNext(
            transport_, checkin_->projectRef, checkin_->publishableKey, receipt);
    }
    Status runWakeHeartbeat(H2DurableFiles& files, core::ResourceCoordinator& resources,
                            const H3WakeHeartbeat& wake, H3CheckinReceipt& receipt) {
        if (!checkin_) return Status::AuthRequired;
        if (storage_.isOtaFrozen()) return Status::OtaFreeze;
        H3HeartbeatQueue queue(files, *checkin_->vault);
        return runH3WakeHeartbeat(queue, resources, transport_, checkin_->projectRef,
                                  checkin_->publishableKey, wake, receipt);
    }
    // Call once on the storage owner task after station Wi-Fi is connected.
    Status runConnectedWakeHeartbeat(H2DurableFiles& files, core::ResourceCoordinator& resources,
        uint32_t taskId, const BatteryReading& battery, std::optional<unsigned> batteryPercent,
        H3CheckinReceipt& receipt);
    // Returns Finished once this wake's connection window expires or its single
    // attempt is consumed. Only Attempt updates result. Sleep stays with the caller.
    H3WakeAction pollWakeHeartbeat(H3WakeWindow& window, H2DurableFiles& files,
        core::ResourceCoordinator& resources, uint32_t taskId, const BatteryReading& battery,
        std::optional<unsigned> batteryPercent, H3CheckinReceipt& receipt, Status& result);
    // Call once per scheduled attempt on the storage owner task.
    Status sendNextMove(const std::string& match) { return moveSync_.sendNext(match); }
    std::optional<Status> pollMoveSync(const std::string& match, uint32_t nowMs) {
        if (!reviewedMovesEnabled_) return std::nullopt;
        return moveSync_.poll(match, nowMs);
    }

private:
    struct CheckinConfig {
        IH2DeviceVault* vault;
        std::string projectRef;
        std::string publishableKey;
    };

    std::string_view playerBearer() const {
        const auto account = session_.verifiedAccount();
        if (account.empty() || !session_.canAccess(account) || session_.isGuestSession()) return {};
        return {session_.credential_.data(), session_.credentialSize_};
    }

    IH2Storage& storage_;
    H2Esp32AuthTransport transport_;
    H2SupabaseAuth auth_;
    H2PlayerSession session_;
    H2Kernel kernel_;
    H2ConsoleStartup startup_;
    H2MoveSync moveSync_;
    const bool reviewedMovesEnabled_;
    std::optional<H2DeviceOwnership> deviceOwnership_;
    std::optional<H2ProtectedPin> protectedPin_;
    std::optional<CheckinConfig> checkin_;
};

}  // namespace amuslate
#endif
