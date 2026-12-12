#include "amuslate/h4_esp32_trial_startup.h"

#ifdef ARDUINO_ARCH_ESP32
#include "amuslate/h2_durable_files.h"
#include "amuslate/h2_storage.h"
#include "amuslate/h4_esp32_image_stage.h"

// Arduino otherwise accepts PENDING_VERIFY in initArduino(), before setup().
extern "C" bool verifyRollbackLater() { return true; }

namespace amuslate {

Status settleH4Esp32Startup(H2DurableFiles& files, IH2Storage& storage,
                            core::ResourceCoordinator& resources, bool rollbackVerified,
                            bool (*applicationHealthy)(), H4TrialOutcome& outcome) {
    H4Esp32InactiveSlot inactive;
    H4Esp32TrialBoot boot(inactive, rollbackVerified);
    H4OtaTrialStore marker(files);
    const auto state = boot.runningState();

    // A serial-installed legacy app can have no valid-state record. Keep that
    // boot compatible only if it was selected and has no managed trial marker.
    if (state == H4BootImageState::Unknown) {
        const auto* running = esp_ota_get_running_partition();
        const auto* selected = esp_ota_get_boot_partition();
        esp_ota_img_states_t raw{};
        const auto inspected = running ? esp_ota_get_state_partition(running, &raw) : ESP_FAIL;
        const bool legacy = inspected == ESP_ERR_NOT_FOUND ||
                            (inspected == ESP_OK && raw == ESP_OTA_IMG_UNDEFINED);
        if (legacy && running && selected && running->address == selected->address && files.mount()) {
            H4OtaTrial pending;
            if (marker.load(pending) == Status::NotFound) {
                outcome = H4TrialOutcome::NoTrial;
                return Status::Ok;
            }
        }
    }

    static mem::ScratchBufferArena scratch;
    H4UpdateCoordinator update(storage, marker, resources, scratch);
    auto health = H4TrialHealth::Pending;
    if (state == H4BootImageState::Trial) {
        storage.setOtaFreeze(true);
        health = boot.rollbackProvisioned() && (!applicationHealthy || applicationHealthy())
            ? H4TrialHealth::Passed : H4TrialHealth::Failed;
    }
    const auto status = update.settle(resources.ownerTask(), boot, health, &outcome);
    if (status != Status::Ok && boot.rollbackProvisioned() &&
        boot.runningState() == H4BootImageState::Trial) {
        // The coordinator cannot settle an unreadable marker filesystem.
        // Reject the candidate while it is still pending.
        const auto rejected = boot.requestRollback();
        return rejected == Status::Ok ? Status::OtaFreeze : rejected;
    }
    return status;
}

} // namespace amuslate
#endif
