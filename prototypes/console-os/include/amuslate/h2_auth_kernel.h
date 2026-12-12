#pragma once

#include "amuslate/h2_storage.h"

namespace amuslate {

// The session implementation must check the current identity, lock, expiry and
// revocation state at each access check. RTC state cannot authorize access.
class IH2KernelSession {
public:
    virtual ~IH2KernelSession() = default;
    virtual bool canAccess(const std::string& account) const = 0;
    virtual bool isGuestSession() const = 0;
    virtual Status onWake(uint64_t nowSec) = 0;
    virtual Status onSleep() = 0;
    virtual Status switchAccount(const std::string& account, bool guest,
                                 const std::string& pin, uint64_t nowSec, bool failIo) = 0;
    virtual Status logout(bool keepSaves, bool failIo) = 0;
};

class H2Kernel {
public:
    H2Kernel(IH2Storage& repo, IH2KernelSession& session);

    BootReport boot(const std::string& account, const RtcResume* rtc, uint64_t nowSec);
    Status loadMatch(const std::string& actor, const std::string& matchId,
                     Checkpoint& out, bool* usedBackup = nullptr);
    Status saveMoveAndCheckpoint(const std::string& actor, Checkpoint& checkpoint,
                                 const OutboxItem* action, uint64_t nowSec);
    Status queueMultiplayerMove(const std::string& actor, Checkpoint& checkpoint,
                                std::string_view actionId, int32_t expectedVersion, uint64_t nowSec);
    Status applyServerAck(const std::string& actor, const AckInfo& ack, Checkpoint& checkpoint);
    Status nextPendingMove(const std::string& actor, const std::string& matchId,
                           OutboxItem& out) const;
    Status writeSdExportSlice(const std::string& actor, const std::string& name,
                              const uint8_t* data, size_t length, uint64_t offset);
    Status finishSdExport(const std::string& actor, const std::string& name,
                          uint32_t size, uint32_t crc);
    Status prepareSleep(const std::string& actor, const Checkpoint* foreground,
                        uint64_t nowSec, RtcResume& outRtc);
    Status switchUser(const std::string& account, bool guest, const std::string& pin,
                      uint64_t nowSec, bool failIo = false);
    Status logoutUser(bool keepSaves = true, bool failIo = false);

    static uint32_t calcRtcCrc(const RtcResume& rtc);
    static bool checkRtcCrc(const RtcResume& rtc);
    bool playable() const;
    uint32_t hapticsFired() const { return hapticsFired_; }

private:
    friend class H2MoveSync;
    Status accessStatus(const std::string& actor) const;
    Status recoverActiveJournal(const std::string& actor);
    IH2Storage& repo_;
    IH2KernelSession& session_;
    std::string bootAccount_;
    uint32_t hapticsFired_ = 0;
};

}  // namespace amuslate
