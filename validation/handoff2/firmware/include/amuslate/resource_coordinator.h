#pragma once
#include <cstdint>
#include <array>
#include <mutex>
#include "amuslate_types.h"

namespace amuslate::core {

struct ResourceToken {
    uint32_t ownerTaskId{0U};
    uint32_t resourceMask{0U};
    bool valid{false};
    std::array<uint64_t, 7> generations{};
    const void* coordinator{nullptr};
};

class ResourceCoordinator {
public:
    void setOwnerTask(uint32_t taskId) noexcept { std::lock_guard<std::mutex> lock(mutex_); if (!heldMask_ && taskId) ownerTaskId_ = taskId; }
    uint32_t ownerTask() const noexcept { std::lock_guard<std::mutex> lock(mutex_); return ownerTaskId_; }

    // Advisory preflight only; does NOT reserve or acquire resources.
    bool canAcquire(uint32_t callerTaskId, ResourceId res,
                    const BatteryReading* batteryForPowerOp = nullptr,
                    uint32_t nowMs = 0U) const noexcept;

    ResourceResult acquire(uint32_t callerTaskId, ResourceId res, ResourceToken& token,
                           const BatteryReading* batteryForPowerOp = nullptr,
                           uint32_t nowMs = 0U) noexcept;

    ResourceResult release(uint32_t callerTaskId, ResourceToken& token, ResourceId specificRes = ResourceId::None) noexcept;
    void releaseAllForTask(uint32_t callerTaskId) noexcept;

    bool isHeld(ResourceId res) const noexcept;
    uint32_t heldMask() const noexcept { std::lock_guard<std::mutex> lock(mutex_); return heldMask_; }

private:
    static uint32_t bitFor(ResourceId res) noexcept;
    static bool isPowerSensitive(ResourceId res) noexcept;
    static bool isBatterySafe(const BatteryReading* batt, uint32_t nowMs) noexcept;
    static bool isCompatibleWithHeld(ResourceId res, uint32_t heldMask) noexcept;

    mutable std::mutex mutex_;
    std::array<uint64_t, 7> generations_{};
    uint64_t nextGeneration_{0};
    uint32_t ownerTaskId_{1U};
    uint32_t heldMask_{0U};
};

class ScopedResourceGuard final {
public:
    ScopedResourceGuard(ResourceCoordinator& coord, uint32_t callerTaskId, ResourceId res,
                        const BatteryReading* batteryForPowerOp = nullptr, uint32_t nowMs = 0U) noexcept;
    ~ScopedResourceGuard() noexcept;

    ScopedResourceGuard(const ScopedResourceGuard&) = delete;
    ScopedResourceGuard& operator=(const ScopedResourceGuard&) = delete;

    ResourceResult status() const noexcept { return status_; }
    bool ok() const noexcept { return status_ == ResourceResult::Ok; }

private:
    ResourceCoordinator& coord_;
    uint32_t callerTaskId_;
    ResourceToken token_{};
    ResourceResult status_{ResourceResult::NotAcquired};
};

} // namespace amuslate::core
