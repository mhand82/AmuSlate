#include "amuslate/h2_auth_kernel.h"
#include "amuslate/h2_memory_diagnostics.h"

#include <cstdio>
#include <cstring>

namespace amuslate {

H2Kernel::H2Kernel(IH2Storage& repo, IH2KernelSession& session)
    : repo_(repo), session_(session) {}

uint32_t H2Kernel::calcRtcCrc(const RtcResume& rtc) {
    RtcResume copy{};
    std::memcpy(&copy, &rtc, sizeof(copy));
    copy.crc32 = 0;
    const auto* bytes = reinterpret_cast<const uint8_t*>(&copy);
    uint32_t crc = 0xffffffffU;
    for (size_t i = 0; i < sizeof(copy); ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ ((crc & 1U) ? 0xedb88320U : 0U);
        }
    }
    return ~crc;
}

bool H2Kernel::checkRtcCrc(const RtcResume& rtc) {
    return rtc.valid && rtc.magic == RtcResume{}.magic && calcRtcCrc(rtc) == rtc.crc32;
}

Status H2Kernel::accessStatus(const std::string& actor) const {
    if (bootAccount_.empty()) return Status::AuthRequired;
    if (actor != bootAccount_) return Status::AccountMismatch;
    if (!session_.canAccess(actor)) return Status::AuthRequired;
    if (repo_.journalState() != JournalState::None) return Status::IoFail;
    return repo_.isMounted() ? Status::Ok : Status::NotMounted;
}

bool H2Kernel::playable() const {
    return accessStatus(bootAccount_) == Status::Ok;
}

Status H2Kernel::recoverActiveJournal(const std::string& actor) {
    [[maybe_unused]] const H2MemoryDiagnostics memory("boot_recovery");
    if (bootAccount_.empty() || !session_.canAccess(actor)) return Status::AuthRequired;
    if (actor != bootAccount_) return Status::AccountMismatch;
    if (repo_.isOtaFrozen()) return Status::OtaFreeze;
    const auto recovered = repo_.recoverJournal(actor);
    if (recovered != Status::Ok) return recovered;
    const auto rebuilt = repo_.rebuildOutbox(actor);
    if (rebuilt != Status::Ok) {
        bootAccount_.clear();
        return rebuilt;
    }
    return accessStatus(actor);
}

BootReport H2Kernel::boot(const std::string& account, const RtcResume* rtc, uint64_t nowSec) {
    [[maybe_unused]] const H2MemoryDiagnostics memory("boot_recovery");
    bootAccount_.clear();
    BootReport report;
    if (account.empty() || account.size() > kMaxAcctLen) {
        report.code = Status::BadArg;
        return report;
    }
    report.code = session_.onWake(nowSec);
    if (report.code != Status::Ok) return report;
    if (!session_.canAccess(account)) {
        report.code = Status::AuthRequired;
        return report;
    }
    report.priorJournal = repo_.journalState();
    if (!repo_.isMounted()) {
        report.code = repo_.mount();
        if (report.code != Status::Ok) return report;
    }
    report.code = repo_.recoverJournal(account);
    if (report.code != Status::Ok) return report;
    report.code = repo_.rebuildOutbox(account);
    if (report.code != Status::Ok) return report;

    bootAccount_ = account;
    report.code = accessStatus(account);
    if (report.code != Status::Ok) {
        bootAccount_.clear();
        return report;
    }
    if (rtc && checkRtcCrc(*rtc) && rtc->silentRestore &&
        std::memchr(rtc->accountId, '\0', sizeof(rtc->accountId)) &&
        std::memchr(rtc->matchId, '\0', sizeof(rtc->matchId)) &&
        std::memchr(rtc->sessionId, '\0', sizeof(rtc->sessionId)) &&
        account == rtc->accountId && rtc->matchId[0] != '\0' &&
        rtc->guest == session_.isGuestSession()) {
        Checkpoint checkpoint;
        if (repo_.loadCheckpoint(account, rtc->matchId, checkpoint) == Status::Ok &&
            checkpoint.sessionId == rtc->sessionId &&
            checkpoint.stateVersion >= rtc->stateVersion) {
            report.matchId = checkpoint.matchId;
            report.silentRestored = true;
        }
    }
    report.ok = report.canPlay = true;
    return report;
}

Status H2Kernel::loadMatch(const std::string& actor, const std::string& matchId,
                           Checkpoint& out, bool* usedBackup) {
    const auto status = accessStatus(actor);
    if (status != Status::Ok) return status;
    return repo_.loadCheckpoint(actor, matchId, out, usedBackup);
}

Status H2Kernel::saveMoveAndCheckpoint(const std::string& actor, Checkpoint& checkpoint,
                                       const OutboxItem* action, uint64_t nowSec) {
    [[maybe_unused]] const H2MemoryDiagnostics memory("checkpoint_save");
    const auto status = accessStatus(actor);
    if (status != Status::Ok) return status;
    if (checkpoint.ownerAccountId != actor ||
        (action && action->ownerAccountId != actor)) return Status::AccountMismatch;
    if (action && session_.isGuestSession()) return Status::AuthRequired;
    const auto previousEpoch = checkpoint.epochSec;
    checkpoint.epochSec = nowSec;
    const auto saved = repo_.commitAtomic(actor, checkpoint, action);
    if (saved == Status::Ok) {
        ++hapticsFired_;
    } else {
        checkpoint.epochSec = previousEpoch;
    }
    return saved;
}

Status H2Kernel::applyServerAck(const std::string& actor, const AckInfo& ack,
                               Checkpoint& checkpoint) {
    [[maybe_unused]] const H2MemoryDiagnostics memory("move_ack");
    const auto status = accessStatus(actor);
    if (status != Status::Ok) return status;
    if (ack.ownerAccountId != actor) return Status::AccountMismatch;
    if (session_.isGuestSession()) return Status::AuthRequired;
    return repo_.applyAck(actor, ack, &checkpoint);
}

Status H2Kernel::nextPendingMove(const std::string& actor, const std::string& matchId,
                                OutboxItem& out) const {
    const auto status = accessStatus(actor);
    if (status != Status::Ok) return status;
    if (session_.isGuestSession()) return Status::AuthRequired;
    return repo_.nextPendingMove(actor, matchId, out);
}

Status H2Kernel::writeSdExportSlice(const std::string& actor, const std::string& name,
                                   const uint8_t* data, size_t length, uint64_t offset) {
    const auto status = accessStatus(actor);
    if (status != Status::Ok) return status;
    return repo_.writeSdSlice(actor, true, name, data, length, offset);
}

Status H2Kernel::finishSdExport(const std::string& actor, const std::string& name,
                               uint32_t size, uint32_t crc) {
    const auto status = accessStatus(actor);
    if (status != Status::Ok) return status;
    return repo_.finishSdExport(actor, name, size, crc);
}

Status H2Kernel::prepareSleep(const std::string& actor, const Checkpoint* foreground,
                              uint64_t nowSec, RtcResume& outRtc) {
    outRtc = RtcResume{};
    auto status = accessStatus(actor);
    if (status != Status::Ok) return status;
    if (repo_.isOtaFrozen()) return Status::OtaFreeze;

    RtcResume resume{};
    if (foreground) {
        if (foreground->ownerAccountId != actor) return Status::AccountMismatch;
        Checkpoint checkpoint = *foreground;
        checkpoint.epochSec = nowSec;
        status = repo_.saveCheckpoint(actor, checkpoint);
        if (status != Status::Ok) return status;

        resume.valid = true;
        resume.guest = session_.isGuestSession();
        resume.silentRestore = true;
        resume.stateVersion = checkpoint.stateVersion;
        std::snprintf(resume.accountId, sizeof(resume.accountId), "%s", actor.c_str());
        std::snprintf(resume.matchId, sizeof(resume.matchId), "%s", checkpoint.matchId.c_str());
        std::snprintf(resume.sessionId, sizeof(resume.sessionId), "%s", checkpoint.sessionId.c_str());
    }
    bootAccount_.clear();
    status = session_.onSleep();
    if (status != Status::Ok) return status;
    if (resume.valid) {
        // Preserve the exact bytes covered by the legacy RTC checksum.
        std::memcpy(&outRtc, &resume, sizeof(outRtc));
        outRtc.crc32 = calcRtcCrc(outRtc);
    }
    return Status::Ok;
}

Status H2Kernel::switchUser(const std::string& account, bool guest, const std::string& pin,
                            uint64_t nowSec, bool failIo) {
    bootAccount_.clear();
    return session_.switchAccount(account, guest, pin, nowSec, failIo);
}

Status H2Kernel::logoutUser(bool keepSaves, bool failIo) {
    bootAccount_.clear();
    return session_.logout(keepSaves, failIo);
}

}  // namespace amuslate
