#pragma once

#include "amuslate/h3_device_checkin.h"
#include "amuslate/resource_coordinator.h"

#include <array>

namespace amuslate {

class H2DurableFiles;

struct H3WakeIdentity {
    std::array<char, 37> submissionId{};
    std::array<char, 21> observedAt{};
    std::array<char, 21> oldestReplay{};
};

// The platform supplies trusted UTC time and 16 bytes from its random source.
Status makeH3WakeIdentity(uint64_t trustedEpochSec, const std::array<uint8_t, 16>& entropy,
                          H3WakeIdentity& identity);

enum class H3WakeAction { Wait, Attempt, Finished };

// One window per scheduled wake. The deadline bounds waiting for prerequisites.
// The HTTPS adapter independently bounds the request.
class H3WakeWindow {
public:
    H3WakeWindow(uint32_t startMs, uint32_t waitMs) : startMs_(startMs), waitMs_(waitMs) {}
    H3WakeAction poll(uint32_t nowMs, bool connected, bool trustedClock, bool resourcesReady = true);
    void cancel() { finished_ = true; }

private:
    uint32_t startMs_;
    uint32_t waitMs_;
    bool finished_ = false;
};

// Single-writer, one-slot queue for wake heartbeat submissions.
// Location observations and credentials are never written to this queue.
class H3HeartbeatQueue {
public:
    H3HeartbeatQueue(H2DurableFiles& files, IH2DeviceVault& vault) : files_(files), vault_(vault) {}

    Status enqueue(std::string_view submissionId, std::string_view observedAt,
                   std::optional<unsigned> batteryPercent);
    // Preserve a retry for the current binding and replace a previous binding's
    // unsendable record with a new heartbeat after a verified local transfer.
    Status ensurePending(std::string_view submissionId, std::string_view observedAt,
                         std::optional<unsigned> batteryPercent, std::string_view oldestReplay = {});
    Status sendNext(IH3CheckinTransport& transport, std::string_view projectRef,
                    const std::string& publishableKey, H3CheckinReceipt& receipt);

private:
    Status put(std::string_view submissionId, std::string_view observedAt,
               std::optional<unsigned> batteryPercent, bool keepCurrent, std::string_view oldestReplay);
    H2DurableFiles& files_;
    IH2DeviceVault& vault_;
};

// Run once when the owner task schedules a check-in. The caller supplies the
// connection state and trusted timestamp and retains control of sleep.
struct H3WakeHeartbeat {
    std::string_view submissionId;
    std::string_view observedAt;
    std::optional<unsigned> batteryPercent;
    uint32_t taskId = 0;
    uint32_t nowMs = 0;
    const BatteryReading* battery = nullptr;
    bool networkReady = false;
    std::string_view oldestReplay{};
};

Status runH3WakeHeartbeat(H3HeartbeatQueue& queue, core::ResourceCoordinator& resources,
    IH3CheckinTransport& transport, std::string_view projectRef, const std::string& publishableKey,
    const H3WakeHeartbeat& wake, H3CheckinReceipt& receipt);

}  // namespace amuslate
