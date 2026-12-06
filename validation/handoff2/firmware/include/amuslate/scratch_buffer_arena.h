#pragma once
#include <array>
#include <mutex>
#include <cstddef>
#include <cstdint>
#include "amuslate_config.h"

namespace amuslate::mem {

enum class ArenaLeaseKind : uint8_t {
    None = 0,
    CheckpointSerialization,
    OutboxSerialization,
    NetworkResponseParse,
    CryptoVerifyScratch
};

// Bounded static arena (28,672 bytes usable on ESP32-WROOM-32D without PSRAM).
// Enforces sequential, non-overlapping borrowing; never holds two 24-25 KiB objects simultaneously.
class ScratchBufferArena {
public:
    ScratchBufferArena() = default;
    ScratchBufferArena(const ScratchBufferArena&) = delete;
    ScratchBufferArena& operator=(const ScratchBufferArena&) = delete;
    struct Lease {
        uint8_t* data{nullptr};
        size_t capacity{0U};
        ArenaLeaseKind kind{ArenaLeaseKind::None};
        uint32_t ownerTaskId{0U};
        bool active{false};
        uint64_t generation{0U};
    };

    bool acquire(uint32_t taskId, ArenaLeaseKind kind, size_t requestedBytes, Lease& outLease) noexcept;
    bool release(uint32_t taskId, Lease& lease, bool scrubSensitive = true) noexcept;
    bool isBorrowed() const noexcept { std::lock_guard<std::mutex> lock(mutex_); return activeKind_ != ArenaLeaseKind::None; }
    ArenaLeaseKind currentKind() const noexcept { std::lock_guard<std::mutex> lock(mutex_); return activeKind_; }
    size_t usableCapacity() const noexcept { return config::kScratchArenaUsableBytes; }

private:
    mutable std::mutex mutex_;
    alignas(16) std::array<uint8_t, config::kScratchArenaUsableBytes> buffer_{};
    ArenaLeaseKind activeKind_{ArenaLeaseKind::None};
    uint32_t activeTaskId_{0U};
    uint64_t generation_{0U};
};

class ScopedArenaLease final {
public:
    ScopedArenaLease(ScratchBufferArena& arena, uint32_t taskId,
                     ArenaLeaseKind kind, size_t requestedBytes, bool scrubOnExit = true) noexcept;
    ~ScopedArenaLease() noexcept;

    ScopedArenaLease(const ScopedArenaLease&) = delete;
    ScopedArenaLease& operator=(const ScopedArenaLease&) = delete;

    bool valid() const noexcept { return lease_.active && lease_.data != nullptr; }
    uint8_t* data() noexcept { return lease_.active ? lease_.data : nullptr; }
    const uint8_t* data() const noexcept { return lease_.active ? lease_.data : nullptr; }
    size_t capacity() const noexcept { return lease_.active ? lease_.capacity : 0U; }

private:
    ScratchBufferArena& arena_;
    uint32_t taskId_;
    bool scrubOnExit_;
    ScratchBufferArena::Lease lease_{};
};

} // namespace amuslate::mem
