#include "amuslate/h4_ota_trial.h"

#include "amuslate/amuslate_types.h"
#include "amuslate/h2_durable_files.h"

namespace amuslate {
namespace {

constexpr auto kPath = "/h4ota-trial";
constexpr std::string_view kMagic = "H4T1";
constexpr size_t kRecordBytes = 16;
constexpr uint32_t kSlotAlignment = 0x10000;
constexpr uint32_t kFlashBytes = 0x400000;

bool validSlot(uint32_t offset) {
    return offset >= kSlotAlignment && offset < kFlashBytes && offset % kSlotAlignment == 0;
}

bool validTrial(const H4OtaTrial& trial) {
    return validSlot(trial.previousOffset) && validSlot(trial.candidateOffset) &&
           trial.previousOffset != trial.candidateOffset;
}

void appendWord(std::string& value, uint32_t word) {
    for (int shift = 24; shift >= 0; shift -= 8)
        value.push_back(static_cast<char>((word >> shift) & 0xff));
}

uint32_t readWord(std::string_view value, size_t offset) {
    uint32_t word = 0;
    for (size_t i = 0; i < 4; ++i)
        word = (word << 8) | static_cast<uint8_t>(value[offset + i]);
    return word;
}

uint32_t checksum(std::string_view bytes) {
    return computeCrc32(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

}  // namespace

H4BootDecision decideH4OtaBoot(uint32_t runningOffset, H4BootImageState state,
                               Status markerStatus, const H4OtaTrial& marker) {
    if (!validSlot(runningOffset) || state == H4BootImageState::Unknown)
        return {H4BootAction::HoldForRecovery, false};
    if (state == H4BootImageState::Rejected)
        return {H4BootAction::RequestRollback, false};
    if (state == H4BootImageState::Trial) {
        if (markerStatus == Status::Ok && validTrial(marker) && runningOffset == marker.candidateOffset)
            return {H4BootAction::VerifyTrial, false};
        return {H4BootAction::RequestRollback, false};
    }
    if (markerStatus == Status::NotFound)
        return {H4BootAction::StartNormally, false};
    if (markerStatus == Status::Ok && validTrial(marker) &&
        (runningOffset == marker.previousOffset || runningOffset == marker.candidateOffset))
        return {H4BootAction::StartNormally, true};
    return {H4BootAction::HoldForRecovery, false};
}

Status H4OtaTrialStore::prepare(const H4OtaTrial& trial) {
    if (!validTrial(trial)) return Status::BadArg;
    H4OtaTrial existing;
    const auto pending = load(existing);
    if (pending == Status::Ok) {
        return existing.previousOffset == trial.previousOffset && existing.candidateOffset == trial.candidateOffset
            ? Status::Ok : Status::OtaFreeze;
    }
    if (pending != Status::NotFound) return pending;
    std::string record(kMagic);
    appendWord(record, trial.previousOffset);
    appendWord(record, trial.candidateOffset);
    appendWord(record, checksum(record));
    return durableReplace(files_, kPath, record, kRecordBytes) ? Status::Ok : Status::IoFail;
}

Status H4OtaTrialStore::load(H4OtaTrial& trial) {
    if (!files_.exists(kPath)) return Status::NotFound;
    std::string record;
    if (!files_.read(kPath, record, kRecordBytes)) return Status::IoFail;
    if (record.size() != kRecordBytes || record.compare(0, kMagic.size(), kMagic) != 0)
        return Status::Corrupted;
    if (readWord(record, 12) != checksum(std::string_view(record).substr(0, 12))) return Status::BadCrc;
    const H4OtaTrial decoded{readWord(record, 4), readWord(record, 8)};
    if (!validTrial(decoded)) return Status::Corrupted;
    trial = decoded;
    return Status::Ok;
}

Status H4OtaTrialStore::clearFinished(uint32_t runningOffset, H4BootImageState state) {
    H4OtaTrial marker;
    const auto status = load(marker);
    if (status != Status::Ok && status != Status::NotFound) return status;
    const auto decision = decideH4OtaBoot(runningOffset, state, status, marker);
    if (decision.freezeWrites()) return Status::OtaFreeze;
    if (!decision.clearMarker) return Status::Ok;
    return files_.remove(kPath) ? Status::Ok : Status::IoFail;
}

Status requestH4TrialBoot(H4OtaTrialStore& store, IH4TrialBoot& platform) {
    if (!platform.rollbackProvisioned()) return Status::OtaFreeze;
    const auto trial = platform.stagedTrial();
    if (!validTrial(trial) || trial.previousOffset != platform.runningOffset())
        return Status::BadArg;
    if (platform.runningState() != H4BootImageState::Stable) return Status::OtaFreeze;
    const auto prepared = store.prepare(trial);
    if (prepared != Status::Ok) return prepared;
    return platform.selectStagedImage();
}

Status settleH4TrialBoot(H4OtaTrialStore& store, IH4TrialBoot& platform, H4TrialHealth health,
                        H4TrialOutcome* outcome) {
    H4OtaTrial marker;
    const auto markerStatus = store.load(marker);
    const auto offset = platform.runningOffset();
    const auto state = platform.runningState();
    const auto decision = decideH4OtaBoot(offset, state, markerStatus, marker);
    if (decision.action == H4BootAction::StartNormally) {
        const auto cleared = store.clearFinished(offset, state);
        if (cleared == Status::Ok && outcome) {
            *outcome = H4TrialOutcome::NoTrial;
            if (decision.clearMarker)
                *outcome = offset == marker.candidateOffset ? H4TrialOutcome::Accepted : H4TrialOutcome::PreviousImage;
        }
        return cleared;
    }
    if (!platform.rollbackProvisioned() || decision.action == H4BootAction::HoldForRecovery)
        return Status::OtaFreeze;
    if (decision.action == H4BootAction::RequestRollback || health == H4TrialHealth::Failed) {
        const auto rollback = platform.requestRollback();
        return rollback == Status::Ok ? Status::OtaFreeze : rollback;
    }
    if (health != H4TrialHealth::Passed) return Status::OtaFreeze;
    const auto accepted = platform.acceptRunningImage();
    if (accepted != Status::Ok) return accepted;
    if (platform.runningOffset() != offset || platform.runningState() != H4BootImageState::Stable)
        return Status::OtaFreeze;
    const auto cleared = store.clearFinished(offset, H4BootImageState::Stable);
    if (cleared == Status::Ok && outcome) *outcome = H4TrialOutcome::Accepted;
    return cleared;
}

}  // namespace amuslate
