#pragma once

#include "amuslate/h4_firmware_download.h"
#include "amuslate/h4_ota_trial.h"
#include "amuslate/resource_coordinator.h"
#include "amuslate/scratch_buffer_arena.h"

namespace amuslate {

class IH2Storage;

// Owner-task entry point for a user-authorized firmware update.
class H4UpdateCoordinator {
public:
    H4UpdateCoordinator(IH2Storage& storage, H4OtaTrialStore& trial,
        core::ResourceCoordinator& resources, mem::ScratchBufferArena& arena)
        : storage_(storage), trial_(trial), resources_(resources), arena_(arena) {}

    // Display a compatible signed release before asking the player to install it.
    Status preview(const H4ReleaseRequest& request, uint32_t task, const BatteryReading& battery,
        uint32_t nowMs, IH4ArtifactReader& source, IH4ManifestVerifier& verifier,
        uint32_t slotBytes, H4VerifiedFirmware& release);

    Status prepare(const H4ReleaseRequest& request, uint32_t task, const BatteryReading& battery,
        uint32_t nowMs, IH4ArtifactReader& source, IH4ManifestVerifier& verifier,
        IH4ImageDigest& digest, IH4InactiveSlot& slot, IH4TrialBoot& boot);

    // Mount the raw marker filesystem before any H2 recovery. An unavailable
    // filesystem keeps the gate closed even if the running slot reports stable.
    Status settle(uint32_t task, IH4TrialBoot& boot, H4TrialHealth health,
                  H4TrialOutcome* outcome = nullptr);

private:
    IH2Storage& storage_;
    H4OtaTrialStore& trial_;
    core::ResourceCoordinator& resources_;
    mem::ScratchBufferArena& arena_;
};

}  // namespace amuslate
