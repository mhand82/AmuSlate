#pragma once

#include "amuslate/h2_types.h"

namespace amuslate {

class H2DurableFiles;

enum class H4BootImageState { Stable, Trial, Rejected, Unknown };
enum class H4BootAction { StartNormally, VerifyTrial, RequestRollback, HoldForRecovery };

struct H4OtaTrial {
    uint32_t previousOffset = 0;
    uint32_t candidateOffset = 0;
};

struct H4BootDecision {
    H4BootAction action;
    bool clearMarker;
    bool freezeWrites() const { return action != H4BootAction::StartNormally; }
};

// Call on boot before allowing save recovery, account mutation, or cloud sync.
// The platform adapter supplies the actual running partition and bootloader state.
H4BootDecision decideH4OtaBoot(uint32_t runningOffset, H4BootImageState state,
                               Status markerStatus, const H4OtaTrial& marker);

class H4OtaTrialStore {
public:
    explicit H4OtaTrialStore(H2DurableFiles& files) : files_(files) {}

    // Publish after image verification and before selecting the candidate slot.
    Status prepare(const H4OtaTrial& trial);
    Status load(H4OtaTrial& trial);
    // A caller may clear only after the boot decision identifies a stable slot.
    Status clearFinished(uint32_t runningOffset, H4BootImageState state);

private:
    friend class H4UpdateCoordinator;
    H2DurableFiles& files_;
};

class IH4TrialBoot {
public:
    virtual ~IH4TrialBoot() = default;
    virtual bool rollbackProvisioned() const = 0;
    virtual H4OtaTrial stagedTrial() const = 0;
    virtual uint32_t runningOffset() const = 0;
    virtual H4BootImageState runningState() const = 0;
    virtual Status selectStagedImage() = 0;
    virtual Status acceptRunningImage() = 0;
    virtual Status requestRollback() = 0;
};

enum class H4TrialHealth { Pending, Passed, Failed };
enum class H4TrialOutcome { NoTrial, Accepted, PreviousImage };

// Selection only happens after the exact staged slot pair is durable.
Status requestH4TrialBoot(H4OtaTrialStore& store, IH4TrialBoot& platform);

// Keep save and sync gates closed unless this returns Ok. The optional outcome
// describes this startup's settlement and stays untouched on failure.
Status settleH4TrialBoot(H4OtaTrialStore& store, IH4TrialBoot& platform, H4TrialHealth health,
                        H4TrialOutcome* outcome = nullptr);

}  // namespace amuslate
