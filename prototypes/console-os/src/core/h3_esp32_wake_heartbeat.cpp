#include "amuslate/h2_esp32_console.h"

#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>

namespace amuslate {

H3WakeAction H2Esp32Console::pollWakeHeartbeat(H3WakeWindow& window, H2DurableFiles& files,
    core::ResourceCoordinator& resources, uint32_t taskId, const BatteryReading& battery,
    std::optional<unsigned> batteryPercent, H3CheckinReceipt& receipt, Status& result) {
    if (!checkin_ || storage_.isOtaFrozen()) {
        window.cancel();
        return H3WakeAction::Finished;
    }
    const auto nowMs = millis();
    const bool ready = resources.canAcquire(taskId, ResourceId::LittleFs) &&
        resources.canAcquire(taskId, ResourceId::RadioWifi, &battery, nowMs);
    const auto action = window.poll(nowMs, WiFi.status() == WL_CONNECTED, transport_.hasTrustedClock(), ready);
    if (action == H3WakeAction::Attempt)
        result = runConnectedWakeHeartbeat(files, resources, taskId, battery, batteryPercent, receipt);
    return action;
}

Status H2Esp32Console::runConnectedWakeHeartbeat(H2DurableFiles& files,
    core::ResourceCoordinator& resources, uint32_t taskId, const BatteryReading& battery,
    std::optional<unsigned> batteryPercent, H3CheckinReceipt& receipt) {
    if (!checkin_) return Status::AuthRequired;
    if (storage_.isOtaFrozen()) return Status::OtaFreeze;
    if (WiFi.status() != WL_CONNECTED) return Status::IoFail;
    const auto epoch = transport_.trustedEpochSec();
    if (!epoch) return Status::AuthRequired;

    std::array<uint8_t, 16> entropy{};
    esp_fill_random(entropy.data(), entropy.size());
    H3WakeIdentity identity;
    const auto prepared = makeH3WakeIdentity(epoch, entropy, identity);
    if (prepared != Status::Ok) return prepared;

    const H3WakeHeartbeat wake{identity.submissionId.data(), identity.observedAt.data(),
        batteryPercent, taskId, millis(), &battery, WiFi.status() == WL_CONNECTED,
        identity.oldestReplay.data()};
    return runWakeHeartbeat(files, resources, wake, receipt);
}

}  // namespace amuslate
#endif
