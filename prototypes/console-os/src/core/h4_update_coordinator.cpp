#include "amuslate/h4_update_coordinator.h"

#include "amuslate/h2_durable_files.h"
#include "amuslate/h2_storage.h"

namespace amuslate {

Status H4UpdateCoordinator::preview(const H4ReleaseRequest& request, uint32_t task,
    const BatteryReading& battery, uint32_t nowMs, IH4ArtifactReader& source,
    IH4ManifestVerifier& verifier, uint32_t slotBytes, H4VerifiedFirmware& release) {
    if (storage_.isOtaFrozen()) return Status::OtaFreeze;
    const core::ScopedResourceGuard radio(resources_, task, ResourceId::RadioWifi, &battery, nowMs);
    if (!radio.ok()) return Status::IoFail;
    return inspectH4FirmwareRelease(request, source, verifier, slotBytes, release);
}

Status H4UpdateCoordinator::prepare(const H4ReleaseRequest& request, uint32_t task,
    const BatteryReading& battery, uint32_t nowMs, IH4ArtifactReader& source,
    IH4ManifestVerifier& verifier, IH4ImageDigest& digest, IH4InactiveSlot& slot, IH4TrialBoot& boot) {
    if (storage_.isOtaFrozen() || !boot.rollbackProvisioned() ||
        boot.runningState() != H4BootImageState::Stable) return Status::OtaFreeze;
    if (storage_.journalState() != JournalState::None) return Status::IoFail;
    if (!storage_.isMounted()) return Status::NotMounted;

    const core::ScopedResourceGuard files(resources_, task, ResourceId::LittleFs);
    if (!files.ok()) return Status::IoFail;
    H4OtaTrial existing{};
    const auto pending = trial_.load(existing);
    if (pending != Status::NotFound) {
        storage_.setOtaFreeze(true);
        return pending == Status::Ok ? Status::OtaFreeze : pending;
    }
    const core::ScopedResourceGuard radio(resources_, task, ResourceId::RadioWifi, &battery, nowMs);
    if (!radio.ok()) return Status::IoFail;
    const core::ScopedResourceGuard scratch(resources_, task, ResourceId::ScratchArena);
    if (!scratch.ok()) return Status::IoFail;
    constexpr size_t chunkBytes = 4096;
    mem::ScopedArenaLease lease(arena_, task, mem::ArenaLeaseKind::CryptoVerifyScratch, chunkBytes);
    if (!lease.valid()) return Status::IoFail;

    storage_.setOtaFreeze(true);
    H4VerifiedFirmware staged{};
    const auto downloaded = downloadAndStageH4Firmware(request, source, verifier, digest, slot,
                                                        lease.data(), chunkBytes, staged);
    if (downloaded != Status::Ok) {
        storage_.setOtaFreeze(false);
        return downloaded;
    }
    const auto selected = requestH4TrialBoot(trial_, boot);
    // A failed selection may still leave the boot intent durable. Keep the
    // freeze until the running image and intent are reconciled at boot.
    if (selected != Status::Ok && trial_.load(existing) == Status::NotFound)
        storage_.setOtaFreeze(false);
    return selected;
}

Status H4UpdateCoordinator::settle(uint32_t task, IH4TrialBoot& boot, H4TrialHealth health,
                                   H4TrialOutcome* outcome) {
    storage_.setOtaFreeze(true);
    const core::ScopedResourceGuard files(resources_, task, ResourceId::LittleFs);
    if (!files.ok()) return Status::IoFail;
    if (!trial_.files_.mount()) return Status::NotMounted;
    if (health == H4TrialHealth::Passed && boot.runningState() == H4BootImageState::Trial) {
        uint64_t total = 0;
        uint64_t used = 0;
        if (!trial_.files_.capacity(total, used) || !total || used > total) {
            // A failed read-only storage probe cannot qualify a candidate.
            health = H4TrialHealth::Failed;
        }
    }
    const auto result = settleH4TrialBoot(trial_, boot, health, outcome);
    if (result == Status::Ok) storage_.setOtaFreeze(false);
    return result;
}

}  // namespace amuslate
