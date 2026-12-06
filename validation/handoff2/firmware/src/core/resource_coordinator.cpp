#include "amuslate/resource_coordinator.h"
#include "amuslate/scratch_buffer_arena.h"
#include <cstring>

namespace amuslate::mem {

bool ScratchBufferArena::acquire(uint32_t taskId, ArenaLeaseKind kind,
                               size_t requestedBytes, Lease& outLease) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (outLease.active) return false;
    outLease = Lease{};
    if (taskId == 0U || kind == ArenaLeaseKind::None) return false;
    if (requestedBytes == 0U || requestedBytes > config::kScratchArenaUsableBytes) return false;
    if (activeKind_ != ArenaLeaseKind::None) return false;

    if (generation_ == UINT64_MAX) return false;
    ++generation_;
    activeKind_ = kind;
    activeTaskId_ = taskId;
    outLease.data = buffer_.data();
    outLease.capacity = config::kScratchArenaUsableBytes;
    outLease.kind = kind;
    outLease.ownerTaskId = taskId;
    outLease.active = true;
    outLease.generation = generation_;
    return true;
}

bool ScratchBufferArena::release(uint32_t taskId, Lease& lease, bool scrubSensitive) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!lease.active || lease.data == nullptr) return false;
    if (activeKind_ == ArenaLeaseKind::None || activeTaskId_ != taskId) return false;

    if (lease.ownerTaskId != taskId || lease.kind != activeKind_ ||
        lease.data != buffer_.data() || lease.generation != generation_) return false;

    (void)scrubSensitive; // Always scrub shared sensitive storage.
    {
        volatile uint8_t* p = buffer_.data();
        for (size_t i = 0U; i < buffer_.size(); ++i) {
            p[i] = 0U;
        }
    }

    lease.data = nullptr;
    lease.capacity = 0U;
    lease.kind = ArenaLeaseKind::None;
    lease.ownerTaskId = 0U;
    lease.active = false;
    lease.generation = 0U;

    activeKind_ = ArenaLeaseKind::None;
    activeTaskId_ = 0U;
    return true;
}

ScopedArenaLease::ScopedArenaLease(ScratchBufferArena& arena, uint32_t taskId,
                                   ArenaLeaseKind kind, size_t requestedBytes,
                                   bool scrubOnExit) noexcept
    : arena_(arena), taskId_(taskId), scrubOnExit_(scrubOnExit) {
    (void)arena_.acquire(taskId_, kind, requestedBytes, lease_);
}

ScopedArenaLease::~ScopedArenaLease() noexcept {
    if (lease_.active) {
        (void)arena_.release(taskId_, lease_, scrubOnExit_);
    }
}

} // namespace amuslate::mem

namespace amuslate::core {

uint32_t ResourceCoordinator::bitFor(ResourceId res) noexcept {
    switch (res) {
        case ResourceId::DisplaySpi:   return (1U << 0);
        case ResourceId::TouchI2c:     return (1U << 1);
        case ResourceId::HapticI2c:    return (1U << 2);
        case ResourceId::LittleFs:     return (1U << 3);
        case ResourceId::SdCard:       return (1U << 4);
        case ResourceId::RadioWifi:    return (1U << 5);
        case ResourceId::ScratchArena: return (1U << 6);
        default:                       return 0U;
    }
}

bool ResourceCoordinator::isPowerSensitive(ResourceId res) noexcept {
    return res == ResourceId::RadioWifi;
}

bool ResourceCoordinator::isBatterySafe(const BatteryReading* batt, uint32_t nowMs) noexcept {
    if (!batt || !batt->valid || !batt->calibrationValid) return false;
    if (batt->millivolts < config::kBatteryMinSafeMv) return false;
    if (nowMs < batt->timestampMs) return false;
    if ((nowMs - batt->timestampMs) > config::kBatteryMaxAgeMs) return false;
    return true;
}

bool ResourceCoordinator::isCompatibleWithHeld(ResourceId res, uint32_t heldMask) noexcept {
    const uint32_t bit = bitFor(res);
    if (bit == 0U) return false;
    if ((heldMask & bit) != 0U) return false;

    const uint32_t dispBit = bitFor(ResourceId::DisplaySpi);
    const uint32_t radioBit = bitFor(ResourceId::RadioWifi);
    const uint32_t fsBit = bitFor(ResourceId::LittleFs);
    const uint32_t sdBit = bitFor(ResourceId::SdCard);

    if (res == ResourceId::TouchI2c) return (heldMask & bitFor(ResourceId::HapticI2c)) == 0U;
    if (res == ResourceId::HapticI2c) return (heldMask & bitFor(ResourceId::TouchI2c)) == 0U;
    if (res == ResourceId::DisplaySpi) {
        return (heldMask & (radioBit | fsBit | sdBit)) == 0U;
    }
    if (res == ResourceId::RadioWifi) {
        return (heldMask & (dispBit | sdBit)) == 0U;
    }
    if (res == ResourceId::LittleFs) {
        return (heldMask & dispBit) == 0U;
    }
    if (res == ResourceId::SdCard) {
        return (heldMask & (dispBit | radioBit)) == 0U;
    }
    return true;
}

bool ResourceCoordinator::canAcquire(uint32_t callerTaskId, ResourceId res,
                                   const BatteryReading* batteryForPowerOp,
                                   uint32_t nowMs) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (callerTaskId == 0U || callerTaskId != ownerTaskId_) return false;
    if (isPowerSensitive(res) && !isBatterySafe(batteryForPowerOp, nowMs)) return false;
    return isCompatibleWithHeld(res, heldMask_);
}

ResourceResult ResourceCoordinator::acquire(uint32_t callerTaskId, ResourceId res,
                                          ResourceToken& token,
                                          const BatteryReading* batteryForPowerOp,
                                          uint32_t nowMs) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (callerTaskId == 0U || callerTaskId != ownerTaskId_) {
        return ResourceResult::UnauthorizedCaller;
    }
    const uint32_t bit = bitFor(res);
    if (bit == 0U) {
        return ResourceResult::NotAcquired;
    }
    if ((heldMask_ & bit) != 0U) {
        return ResourceResult::NestedBorrow;
    }
    if (isPowerSensitive(res) && !isBatterySafe(batteryForPowerOp, nowMs)) {
        return ResourceResult::InvalidBattery;
    }
    if (!isCompatibleWithHeld(res, heldMask_)) {
        return ResourceResult::Conflict;
    }

    if (token.valid) {
        if (token.coordinator != this || token.ownerTaskId != callerTaskId || !token.resourceMask || (token.resourceMask & heldMask_) != token.resourceMask) return ResourceResult::NotAcquired;
        for (unsigned i=0; i<7; ++i) if ((token.resourceMask & (1U<<i)) && token.generations[i] != generations_[i]) return ResourceResult::NotAcquired;
    } else { token = ResourceToken{}; }
    if (nextGeneration_ == UINT64_MAX) return ResourceResult::NotAcquired;
    for (unsigned i=0; i<7; ++i) if (bit == (1U<<i)) token.generations[i] = generations_[i] = ++nextGeneration_;
    token.coordinator = this;
    heldMask_ |= bit;
    token.ownerTaskId = callerTaskId;
    token.resourceMask |= bit;
    token.valid = true;
    return ResourceResult::Ok;
}

ResourceResult ResourceCoordinator::release(uint32_t callerTaskId, ResourceToken& token,
                                          ResourceId specificRes) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (callerTaskId == 0U || callerTaskId != ownerTaskId_) {
        return ResourceResult::UnauthorizedCaller;
    }
    if (!token.valid || token.resourceMask == 0U) {
        return ResourceResult::NotAcquired;
    }

    const uint32_t targetMask = (specificRes == ResourceId::None)
                                    ? token.resourceMask
                                    : bitFor(specificRes);
    if (targetMask == 0U || (token.resourceMask & targetMask) == 0U) {
        return ResourceResult::NotAcquired;
    }

    if (token.coordinator != this || token.ownerTaskId != callerTaskId || (targetMask & heldMask_) != targetMask || (targetMask & token.resourceMask) != targetMask) return ResourceResult::NotAcquired;
    for (unsigned i=0; i<7; ++i) if ((targetMask & (1U<<i)) && token.generations[i] != generations_[i]) return ResourceResult::NotAcquired;
    heldMask_ &= ~targetMask;
    token.resourceMask &= ~targetMask;
    if (token.resourceMask == 0U) {
        token.valid = false;
    }
    return ResourceResult::Ok;
}

void ResourceCoordinator::releaseAllForTask(uint32_t callerTaskId) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (callerTaskId != 0U && callerTaskId == ownerTaskId_) {
        heldMask_ = 0U;
    }
}

bool ResourceCoordinator::isHeld(ResourceId res) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    const uint32_t bit = bitFor(res);
    return bit != 0U && ((heldMask_ & bit) != 0U);
}

ScopedResourceGuard::ScopedResourceGuard(ResourceCoordinator& coord, uint32_t callerTaskId,
                                         ResourceId res, const BatteryReading* batteryForPowerOp,
                                         uint32_t nowMs) noexcept
    : coord_(coord), callerTaskId_(callerTaskId) {
    status_ = coord_.acquire(callerTaskId_, res, token_, batteryForPowerOp, nowMs);
}

ScopedResourceGuard::~ScopedResourceGuard() noexcept {
    if (token_.valid && token_.resourceMask != 0U) {
        (void)coord_.release(callerTaskId_, token_, ResourceId::None);
    }
}

} // namespace amuslate::core
