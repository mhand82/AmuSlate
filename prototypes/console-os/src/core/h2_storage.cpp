#include "amuslate/h2_storage.h"
#include "amuslate/h2_record.h"
#include <cstdio>
#include <cstring>
#include <map>

namespace amuslate {

namespace {

uint32_t crc32Str(const std::string& s) { return computeCrc32(reinterpret_cast<const uint8_t*>(s.data()), s.size()); }

bool validId(const std::string& id, size_t maxLen) {
    if (id.empty() || id.size() > maxLen) return false;
    if (id == "." || id == "..") return false;
    for (char c : id) {
        bool ok = (c >= 'a' && c <= 'z') ||
                  (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') ||
                  (c == '_' || c == '-' || c == '.');
        if (!ok) return false;
    }
    return true;
}

bool badSubpath(const std::string& p) {
    return p.empty() || p.find("..") != std::string::npos || p.find('\\') != std::string::npos || p[0] == '/';
}

}  // namespace

class H2StorageRepo : public IH2Storage {
public:
    explicit H2StorageRepo(uint64_t capBytes = 1048576ULL) : capBytes_(capBytes) {}

    Status mount() override { mounted_ = true; return Status::Ok; }
    bool isMounted() const override { return mounted_; }
    void setOtaFreeze(bool freeze) override { otaFreeze_ = freeze; }
    bool isOtaFrozen() const override { return otaFreeze_; }
    JournalState journalState() const override { return journal_; }

    AdmissionInfo checkAdmission(
        const std::string& actor,
        uint64_t cpBytes,
        uint64_t outboxBytes,
        bool withBackupAndTmp,
        bool addOutboxSlot) const override {
        AdmissionInfo info{};
        info.usableBytes = 0ULL;
        if (!mounted_) { info.code = Status::NotMounted; return info; }
        if (!validId(actor, kMaxAcctLen)) { info.code = Status::BadArg; return info; }

        const uint64_t mult = withBackupAndTmp ? 3ULL : 1ULL;
        if (cpBytes > 0ULL && cpBytes > (UINT64_MAX / mult)) { info.code = Status::BadArg; return info; }
        if (outboxBytes > 0ULL && outboxBytes > (UINT64_MAX / 2ULL)) { info.code = Status::BadArg; return info; }

        if (cpBytes > (kMaxPublicBytes + kMaxPrivateBytes + 512ULL) || outboxBytes > kMaxOutboxBytes) {
            info.code = Status::TooLarge;
            return info;
        }
        if (addOutboxSlot && outbox_.size() >= kMaxOutboxEntries) {
            info.code = Status::NoSpace;
            return info;
        }

        if (addOutboxSlot) {
            uint64_t total = outboxBytes;
            for (const auto& kv : outbox_) total += kv.second.item.payloadJson.size();
            if (total > kMaxOutboxBytes) { info.code = Status::NoSpace; return info; }
        }
        uint64_t need = cpBytes * mult;
        uint64_t obNeed = withBackupAndTmp ? (outboxBytes * 2ULL) : outboxBytes;
        if (need > UINT64_MAX - obNeed) { info.code = Status::BadArg; return info; }
        need += obNeed;
        if (withBackupAndTmp) {
            if (need > UINT64_MAX - 256ULL) { info.code = Status::BadArg; return info; }
            need += 256ULL;
        }
        info.neededBytes = need;

        uint64_t used = usedBytes();
        if (used > capBytes_ || kLittleFsReserveBytes > capBytes_ - used) { info.code = Status::NoSpace; return info; }
        uint64_t avail = capBytes_ - (used + kLittleFsReserveBytes);
        constexpr uint64_t metadataSlack = 65536ULL;
        if (avail < metadataSlack) { info.code = Status::NoSpace; return info; }
        avail -= metadataSlack;
        info.usableBytes = avail;
        if (need > avail) { info.code = Status::NoSpace; return info; }

        info.ok = true;
        info.code = Status::Ok;
        return info;
    }

    Status saveCheckpoint(const std::string& actor, const Checkpoint& cp) override {
        if (!mounted_) return Status::NotMounted;
        if (journal_ != JournalState::None) return Status::IoFail;
        if (otaFreeze_) return Status::OtaFreeze;
        if (!validId(actor, kMaxAcctLen) || !validId(cp.ownerAccountId, kMaxAcctLen) || !validId(cp.matchId, kMaxMatchLen)) {
            return Status::BadArg;
        }
        if (actor != cp.ownerAccountId) return Status::AccountMismatch;
        if (cp.publicJson.size() > kMaxPublicBytes || cp.privateJson.size() > kMaxPrivateBytes) return Status::TooLarge;

        std::string enc;
        if (!encodeCp(cp, enc)) return Status::BadArg;
        if (!primaryCp_.count(actor + "/" + cp.matchId) && primaryCp_.size() >= kMaxConcurrentMatches) return Status::NoSpace;
        AdmissionInfo adm = checkAdmission(actor, enc.size(), 0ULL, true, false);
        if (!adm.ok) return adm.code;

        tmpCp_[actor + "/" + cp.matchId] = enc;
        auto prev = primaryCp_.find(actor + "/" + cp.matchId);
        if (prev != primaryCp_.end()) {
            Checkpoint old{};
            if (decodeCp(prev->second, old) == Status::Ok && old.ownerAccountId == actor && old.matchId == cp.matchId)
                backupCp_[actor + "/" + cp.matchId] = prev->second;
        }
        primaryCp_[actor + "/" + cp.matchId] = enc;
        tmpCp_.erase(actor + "/" + cp.matchId);
        return Status::Ok;
    }

    Status loadCheckpoint(const std::string& actor, const std::string& matchId, Checkpoint& out, bool* usedBak) override {
        if (usedBak) *usedBak = false;
        if (!mounted_) return Status::NotMounted;
        if (!validId(actor, kMaxAcctLen) || !validId(matchId, kMaxMatchLen)) return Status::BadArg;

        auto p = primaryCp_.find(actor + "/" + matchId);
        if (p != primaryCp_.end()) {
            Checkpoint dec{};
            Status st = decodeCp(p->second, dec);
            if (st == Status::Ok) {
                if (dec.ownerAccountId != actor || dec.matchId != matchId) return Status::AccountMismatch;
                out = dec;
                return Status::Ok;
            }
            auto b = backupCp_.find(actor + "/" + matchId);
            if (b != backupCp_.end()) {
                Checkpoint bDec{};
                if (decodeCp(b->second, bDec) == Status::Ok) {
                    if (bDec.ownerAccountId != actor || bDec.matchId != matchId) return Status::AccountMismatch;
                    out = bDec;
                    if (usedBak) *usedBak = true;
                    return Status::Ok;
                }
            }
            return st;
        }

        auto b = backupCp_.find(actor + "/" + matchId);
        if (b != backupCp_.end()) {
            Checkpoint bDec{};
            Status st = decodeCp(b->second, bDec);
            if (st != Status::Ok) return st;
            if (bDec.ownerAccountId != actor || bDec.matchId != matchId) return Status::AccountMismatch;
            out = bDec;
            if (usedBak) *usedBak = true;
            return Status::Ok;
        }
        return Status::NotFound;
    }

    Status migrateLegacy(
        const std::string& actor,
        const std::string& matchId,
        const std::string& rawLegacy,
        bool ownershipVerified,
        const std::string& verifiedOwner,
        Checkpoint& out) override {
        if (!mounted_) return Status::NotMounted;
        if (journal_ != JournalState::None) return Status::IoFail;
        if (otaFreeze_) return Status::OtaFreeze;
        if (!validId(actor, kMaxAcctLen) || !validId(matchId, kMaxMatchLen)) return Status::BadArg;
        if (!ownershipVerified || verifiedOwner.empty()) {
            quarantine_[actor + "/" + matchId] = rawLegacy;
            return Status::PathTraversal;
        }
        if (!validId(verifiedOwner, kMaxAcctLen) || verifiedOwner != actor) return Status::AccountMismatch;
        if (rawLegacy.size() > kMaxPublicBytes) return Status::TooLarge;

        Checkpoint cp{};
        cp.ownerAccountId = actor;
        cp.matchId = matchId;
        cp.gameSlug = "legacy_pack";
        cp.sessionId = "mig_sess";
        cp.syncState = 6U;
        cp.publicJson = rawLegacy;
        Status st = saveCheckpoint(actor, cp);
        if (st == Status::Ok) out = cp;
        return st;
    }

    Status enqueueOutbox(const std::string& actor, const OutboxItem& item) override {
        if (journal_ != JournalState::None) return Status::IoFail;
        if (otaFreeze_) return Status::OtaFreeze;
        return enqueueInternal(actor, item);
    }

private:
    Status enqueueInternal(const std::string& actor, const OutboxItem& item) {
        if (!mounted_) return Status::NotMounted;
        if (!validId(actor, kMaxAcctLen) || !validId(item.ownerAccountId, kMaxAcctLen) ||
            !validId(item.matchId, kMaxMatchLen) || !validId(item.actionId, kMaxActionLen)) {
            return Status::BadArg;
        }
        if (actor != item.ownerAccountId) return Status::AccountMismatch;
        if (item.payloadJson.size() > kMaxOutboxBytes) return Status::TooLarge;

        uint32_t pCrc = crc32Str(item.payloadJson);
        auto it = outbox_.find(item.actionId);
        if (it != outbox_.end()) {
            if (it->second.item.ownerAccountId != item.ownerAccountId ||
                it->second.item.matchId != item.matchId ||
                it->second.item.expectedVersion != item.expectedVersion ||
                it->second.payloadCrc != pCrc ||
                it->second.item.actionType != item.actionType ||
                it->second.item.payloadJson != item.payloadJson) {
                return Status::BadCrc;
            }
            return Status::Ok;
        }

        AdmissionInfo adm = checkAdmission(actor, 0ULL, item.payloadJson.size(), true, true);
        if (!adm.ok) return adm.code;

        Entry rec{};
        rec.item = item;
        rec.item.state = OutboxState::Pending;
        rec.payloadCrc = pCrc;
        outbox_[item.actionId] = rec;
        return Status::Ok;
    }

public:
    Status commitAtomic(const std::string& actor, const Checkpoint& cp, const OutboxItem* optItem) override {
        if (!mounted_) return Status::NotMounted;
        if (journal_ != JournalState::None) return Status::IoFail;
        if (otaFreeze_) return Status::OtaFreeze;
        if (!validId(actor, kMaxAcctLen) || !validId(cp.ownerAccountId, kMaxAcctLen) || !validId(cp.matchId, kMaxMatchLen)) {
            return Status::BadArg;
        }
        if (actor != cp.ownerAccountId) return Status::AccountMismatch;
        if (optItem != nullptr) {
            if (!validId(optItem->actionId, kMaxActionLen) || optItem->ownerAccountId != actor || optItem->matchId != cp.matchId) {
                return Status::AccountMismatch;
            }
        }

        std::string enc;
        if (!encodeCp(cp, enc)) return Status::BadArg;
        bool newAction = optItem != nullptr;
        if (optItem) {
            auto existing = outbox_.find(optItem->actionId);
            if (existing != outbox_.end()) {
                const auto& old = existing->second.item;
                if (old.ownerAccountId != actor || old.matchId != cp.matchId ||
                    old.expectedVersion != optItem->expectedVersion ||
                    old.actionType != optItem->actionType || old.payloadJson != optItem->payloadJson)
                    return Status::BadCrc;
                // A retry must not overwrite a newer checkpoint.
                return Status::Ok;
            }
        }
        if (!primaryCp_.count(actor + "/" + cp.matchId) && primaryCp_.size() >= kMaxConcurrentMatches) return Status::NoSpace;
        uint64_t obSz = newAction ? optItem->payloadJson.size() : 0ULL;
        AdmissionInfo adm = checkAdmission(actor, enc.size(), obSz, true, newAction);
        if (!adm.ok) return adm.code;

        journal_ = JournalState::Prepared;
        journalAcct_ = actor;
        tmpCp_[actor + "/" + cp.matchId] = enc;
        if (optItem != nullptr) tmpOb_[optItem->actionId] = *optItem;

        journal_ = JournalState::Committed;
        auto prev = primaryCp_.find(actor + "/" + cp.matchId);
        if (prev != primaryCp_.end()) {
            Checkpoint old{};
            if (decodeCp(prev->second, old) == Status::Ok && old.ownerAccountId == actor && old.matchId == cp.matchId)
                backupCp_[actor + "/" + cp.matchId] = prev->second;
        }
        primaryCp_[actor + "/" + cp.matchId] = enc;
        tmpCp_.erase(actor + "/" + cp.matchId);

        if (newAction) {
            Entry rec{};
            rec.item = *optItem;
            rec.item.state = OutboxState::Pending;
            rec.payloadCrc = crc32Str(optItem->payloadJson);
            outbox_[optItem->actionId] = rec;
            tmpOb_.erase(optItem->actionId);
        }
        clearJournal();
        return Status::Ok;
    }

    Status recoverJournal(const std::string& actor) override {
        if (!mounted_) return Status::NotMounted;
        if (journal_ == JournalState::None) {
            tmpCp_.clear();
            tmpOb_.clear();
            return Status::Ok;
        }
        if (!validId(actor, kMaxAcctLen) || journalAcct_ != actor) return Status::AccountMismatch;
        if (otaFreeze_) return Status::OtaFreeze;

        if (journal_ == JournalState::Prepared) {
            tmpCp_.clear();
            tmpOb_.clear();
            clearJournal();
            return Status::Ok;
        }
        if (journal_ == JournalState::Committed) {
            if (otaFreeze_) return Status::OtaFreeze;
            if (tmpCp_.size() != 1 || tmpOb_.size() > 1) return Status::Corrupted;
            for (const auto& kv : tmpCp_) {
                Checkpoint cp{};
                Status st = decodeCp(kv.second, cp);
                if (st != Status::Ok) return st;
                if (cp.ownerAccountId != actor || kv.first != actor + "/" + cp.matchId) return Status::AccountMismatch;
            }
            for (const auto& kv : tmpOb_) {
                if (kv.second.ownerAccountId != actor || kv.first != kv.second.actionId || (!tmpCp_.empty() && tmpCp_.begin()->first != actor + "/" + kv.second.matchId)) return Status::AccountMismatch;
                Status st = enqueueInternal(actor, kv.second);
                if (st != Status::Ok) return st;
            }
            for (const auto& kv : tmpCp_) {
                Checkpoint cp{};
                if (decodeCp(kv.second, cp) == Status::Ok && cp.ownerAccountId == actor) {
                    auto prev = primaryCp_.find(kv.first);
                    Checkpoint old{};
                    if (prev != primaryCp_.end() && prev->second != kv.second && decodeCp(prev->second, old) == Status::Ok && old.ownerAccountId == actor && kv.first == actor + "/" + old.matchId) backupCp_[kv.first] = prev->second;
                    primaryCp_[kv.first] = kv.second;
                }
            }
            tmpCp_.clear();
            tmpOb_.clear();
            clearJournal();
            return Status::Ok;
        }
        return Status::Corrupted;
    }

    Status listOutbox(const std::string& actor, std::vector<OutboxItem>& out) const override {
        out.clear();
        if (!mounted_) return Status::NotMounted;
        if (journal_ != JournalState::None) return Status::IoFail;
        if (!validId(actor, kMaxAcctLen)) return Status::BadArg;
        for (const auto& kv : outbox_) {
            if (kv.second.item.ownerAccountId == actor) out.push_back(kv.second.item);
        }
        return Status::Ok;
    }

    Status applyAck(const std::string& actor, const AckInfo& ack, Checkpoint* optCp) override {
        if (!mounted_) return Status::NotMounted;
        if (journal_ != JournalState::None) return Status::IoFail;
        if (!validId(actor, kMaxAcctLen) || !validId(ack.matchId, kMaxMatchLen) || !validId(ack.actionId, kMaxActionLen)) {
            return Status::BadArg;
        }
        auto it = outbox_.find(ack.actionId);
        if (it == outbox_.end()) return Status::NotFound;
        if (it->second.item.ownerAccountId != actor || it->second.item.matchId != ack.matchId) {
            return Status::AccountMismatch;
        }
        if (ack.ownerAccountId != actor) return Status::AccountMismatch;
        if (otaFreeze_) return Status::OtaFreeze;
        if (ack.stale40001) {
            it->second.item.state = OutboxState::StaleConflict;
            it->second.item.lastError = 40001;
            return Status::Ok;
        }
        if (!ack.accepted) return Status::Ok;

        if (optCp != nullptr && optCp->matchId == ack.matchId && optCp->ownerAccountId == actor) {
            if (ack.serverVersion >= optCp->ackedCloudVersion && ack.serverVersion == optCp->stateVersion) {
                optCp->ackedCloudVersion = ack.serverVersion;
                optCp->activeSeat = ack.activeSeat;
                optCp->syncState = 2U;
            }
            Status st = saveCheckpoint(actor, *optCp);
            if (st != Status::Ok) return st;
        }
        if (optCp == nullptr || optCp->ownerAccountId != actor || optCp->matchId != ack.matchId || optCp->ackedCloudVersion < ack.serverVersion) return Status::BadVersion;
        outbox_.erase(it);
        return Status::Ok;
    }

    Status markOutboxState(const std::string& actor, const std::string& actionId, OutboxState st, int32_t errCode) override {
        if (!mounted_) return Status::NotMounted;
        if (journal_ != JournalState::None) return Status::IoFail;
        auto it = outbox_.find(actionId);
        if (it == outbox_.end()) return Status::NotFound;
        if (it->second.item.ownerAccountId != actor) return Status::AccountMismatch;
        it->second.item.state = st;
        it->second.item.lastError = errCode;
        return Status::Ok;
    }

    Status rebuildOutbox(const std::string& actor) override {
        if (!mounted_) return Status::NotMounted;
        if (journal_ != JournalState::None) return Status::IoFail;
        if (!validId(actor, kMaxAcctLen)) return Status::BadArg;
        size_t cnt = 0U;
        for (auto& kv : outbox_) {
            if (kv.second.item.ownerAccountId == actor) {
                ++cnt;
                if (cnt > kMaxOutboxEntries) return Status::NoSpace;
                if (crc32Str(kv.second.item.payloadJson) != kv.second.payloadCrc) {
                    kv.second.item.state = OutboxState::Corrupted;
                }
            }
        }
        return Status::Ok;
    }

    Status saveCloudRecord(const std::string& actor, const CloudSyncRecord& rec) override {
        if (!mounted_) return Status::NotMounted;
        if (journal_ != JournalState::None) return Status::IoFail;
        if (!validId(actor, kMaxAcctLen) || actor != rec.ownerAccountId) return Status::AccountMismatch;
        cloud_[actor + ":" + rec.gameId + ":" + rec.saveId] = rec;
        return Status::Ok;
    }

    Status loadCloudRecord(const std::string& actor, const std::string& gameId, const std::string& saveId, CloudSyncRecord& out) const override {
        if (!mounted_) return Status::NotMounted;
        if (!validId(actor, kMaxAcctLen)) return Status::BadArg;
        auto it = cloud_.find(actor + ":" + gameId + ":" + saveId);
        if (it == cloud_.end()) return Status::NotFound;
        out = it->second;
        return Status::Ok;
    }

    Status writeSdSlice(const std::string& actor, bool sdPresent, const std::string& relPath, const uint8_t* buf, size_t len, uint64_t off) override {
        if (!mounted_) return Status::NotMounted;
        if (journal_ != JournalState::None) return Status::IoFail;
        if (!validId(actor, kMaxAcctLen)) return Status::BadArg;
        if (!sdPresent) return Status::NoMedia;
        if (badSubpath(relPath)) return Status::PathTraversal;
        if (buf == nullptr && len > 0U) return Status::BadArg;
        std::string& dst = sd_[actor + "/" + relPath];
        if (off + len > dst.size()) dst.resize(static_cast<size_t>(off + len), '\0');
        if (len > 0U) std::memcpy(&dst[static_cast<size_t>(off)], buf, len);
        return Status::Ok;
    }

    Status runLifecycleOp(const std::string& actor, const std::string& targetAcct, CleanupOp op, bool failIo) override {
        if (!mounted_) return Status::NotMounted;
        if (journal_ != JournalState::None) return Status::IoFail;
        if (!validId(actor, kMaxAcctLen) || !validId(targetAcct, kMaxAcctLen)) return Status::BadArg;
        if (op == CleanupOp::FactoryReset) return Status::AuthRequired;
        if (actor != targetAcct) return Status::AccountMismatch;
        if (failIo) return Status::IoFail;

        if (op == CleanupOp::RemoveAccountFromConsole) {
            for (auto it = primaryCp_.begin(); it != primaryCp_.end();) {
                Checkpoint cp{};
                if (decodeCp(it->second, cp) == Status::Ok && cp.ownerAccountId == targetAcct) it = primaryCp_.erase(it);
                else ++it;
            }
            for (auto it = backupCp_.begin(); it != backupCp_.end();) {
                Checkpoint cp{};
                if (decodeCp(it->second, cp) == Status::Ok && cp.ownerAccountId == targetAcct) it = backupCp_.erase(it);
                else ++it;
            }
            for (auto it = outbox_.begin(); it != outbox_.end();) {
                if (it->second.item.ownerAccountId == targetAcct) it = outbox_.erase(it);
                else ++it;
            }
        } else if (op == CleanupOp::FactoryReset) {
            primaryCp_.clear();
            backupCp_.clear();
            tmpCp_.clear();
            outbox_.clear();
            tmpOb_.clear();
            cloud_.clear();
            sd_.clear();
            quarantine_.clear();
            clearJournal();
        }
        return Status::Ok;
    }

    void corruptPrimaryForTest(const std::string& actor, const std::string& matchId) {
        auto it = primaryCp_.find(actor + "/" + matchId);
        if (it != primaryCp_.end() && !it->second.empty()) it->second.back() ^= 0xFF;
    }

    void forcePreparedJournalForTest(const std::string& actor, const std::string& matchId, const Checkpoint& cp) {
        std::string enc;
        if (encodeCp(cp, enc)) {
            journal_ = JournalState::Prepared;
            journalAcct_ = actor;
            tmpCp_[actor + "/" + matchId] = enc;
        }
    }

#ifdef AMUSLATE_H2_TEST
    void stageCommittedForTest(const Checkpoint& cp, const OutboxItem* item, bool corrupt = false) {
        forcePreparedJournalForTest(cp.ownerAccountId, cp.matchId, cp);
        if (item) tmpOb_[item->actionId] = *item;
        if (corrupt) tmpCp_.begin()->second.back() ^= 0xFF;
        journal_ = JournalState::Committed;
    }
#endif

private:
    struct Entry {
        OutboxItem item{};
        uint32_t payloadCrc = 0U;
    };

    void clearJournal() {
        journal_ = JournalState::None;
        journalAcct_.clear();
    }

    uint64_t usedBytes() const {
        uint64_t u = 0ULL;
        for (const auto& kv : primaryCp_) u += kv.second.size();
        for (const auto& kv : backupCp_) u += kv.second.size();
        for (const auto& kv : tmpCp_) u += kv.second.size();
        for (const auto& kv : outbox_) u += kv.second.item.payloadJson.size() + 128ULL;
        return u;
    }

    static bool encodeCp(const Checkpoint& cp, std::string& out) { return encodeH2Record(cp,out); }
    static Status decodeCp(const std::string& raw, Checkpoint& out) { return decodeH2Record(raw,out); }

    uint64_t capBytes_ = 1048576ULL;
    bool mounted_ = false;
    bool otaFreeze_ = false;
    JournalState journal_ = JournalState::None;
    std::string journalAcct_;
    std::map<std::string, std::string> primaryCp_;
    std::map<std::string, std::string> backupCp_;
    std::map<std::string, std::string> tmpCp_;
    std::map<std::string, Entry> outbox_;
    std::map<std::string, OutboxItem> tmpOb_;
    std::map<std::string, CloudSyncRecord> cloud_;
    std::map<std::string, std::string> sd_;
    std::map<std::string, std::string> quarantine_;
};

}  // namespace amuslate