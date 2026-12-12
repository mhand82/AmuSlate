#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "amuslate_config.h"

namespace amuslate {

enum class GrayLevel : uint8_t {
    Black = 0,     // 00
    DarkGray = 1,  // 01
    LightGray = 2, // 10
    White = 3      // 11
};

enum class DisplayResult : uint8_t {
    Ok = 0,
    NotInitialized,
    InvalidArgument,
    InvalidState,
    IncompleteFrame,
    DuplicatePage,
    OutOfBounds,
    Timeout,
    Unsupported,
    HardwareError
};

enum class ResourceId : uint8_t {
    None = 0,
    DisplaySpi,
    TouchI2c,
    HapticI2c,
    LittleFs,
    SdCard,
    RadioWifi,
    ScratchArena
};

enum class ResourceResult : uint8_t {
    Ok = 0,
    UnauthorizedCaller,
    Conflict,
    NestedBorrow,
    InvalidBattery,
    InsufficientMemory,
    NotAcquired
};

// Revised enumerations with explicit legacy translation helpers (never raw int cast)
enum class GameplayTopology : uint8_t {
    Unknown = 0,
    SoloLocal = 1,
    TurnBasedAsync = 2,
    LiveRoom = 3
};

enum class TurnState : uint8_t {
    Unknown = 0,
    LocalTurn = 1,
    RemoteTurn = 2,
    Resolved = 3
};

enum class MatchLifecycle : uint8_t {
    Unknown = 0,
    Active = 1,
    Paused = 2,
    Completed = 3,
    Abandoned = 4
};

enum class SyncState : uint8_t {
    Unknown = 0,
    LocalOnly = 1,
    PendingSync = 2,
    Synced = 3,
    Conflict = 4
};

enum class OutboxActionType : uint8_t {
    Unknown = 0,
    MoveSubmit = 1,
    MatchCreate = 2,
    MatchQuit = 3,
    RecoveryCheckin = 4
};

enum class OutboxActionStatus : uint8_t {
    Unknown = 0,
    Queued = 1,
    InFlight = 2,
    Acknowledged = 3,
    Failed = 4
};

enum class FrameDecodeStatus : uint8_t {
    Ok = 0,
    InvalidMagic,
    UnsupportedContainerVersion,
    UnsupportedCheckpointSchema,
    MalformedHeaderFields,
    StringNotTerminatedOrOverflow,
    PayloadLengthExceeded,
    InvalidEnumValue,
    CrcMismatch,
    Legacy128DetectedRequiresMigration,
    IdentityMismatch
};

enum class StorageAdmissionStatus : uint8_t {
    Admitted = 0,
    InsufficientFreeSpace,
    ProtectedReserveViolation,
    MaxMatchesExceeded,
    MaxOutboxExceeded,
    PayloadBoundsExceeded,
    OtaPendingHealthFreeze
};

constexpr GameplayTopology translateLegacyTopology(uint8_t legacy) noexcept {
    switch (legacy) {
        case 0: return GameplayTopology::SoloLocal;
        case 1: return GameplayTopology::TurnBasedAsync;
        case 2: return GameplayTopology::LiveRoom;
        default: return GameplayTopology::Unknown;
    }
}

constexpr TurnState translateLegacyTurnState(uint8_t legacy) noexcept {
    switch (legacy) {
        case 0: return TurnState::LocalTurn;
        case 1: return TurnState::RemoteTurn;
        case 2: return TurnState::Resolved;
        default: return TurnState::Unknown;
    }
}

constexpr MatchLifecycle translateLegacyMatchLifecycle(uint8_t legacy) noexcept {
    switch (legacy) {
        case 0: return MatchLifecycle::Active;
        case 1: return MatchLifecycle::Paused;
        case 2: return MatchLifecycle::Completed;
        default: return MatchLifecycle::Unknown;
    }
}

constexpr SyncState translateLegacySyncState(uint8_t legacy) noexcept {
    switch (legacy) {
        case 0: return SyncState::LocalOnly;
        case 1: return SyncState::PendingSync;
        case 2: return SyncState::Synced;
        default: return SyncState::Unknown;
    }
}

constexpr OutboxActionType translateLegacyOutboxType(uint8_t legacy) noexcept {
    switch (legacy) {
        case 0: return OutboxActionType::MoveSubmit;
        case 1: return OutboxActionType::MatchCreate;
        case 2: return OutboxActionType::MatchQuit;
        default: return OutboxActionType::Unknown;
    }
}

constexpr OutboxActionStatus translateLegacyOutboxStatus(uint8_t legacy) noexcept {
    switch (legacy) {
        case 0: return OutboxActionStatus::Queued;
        case 1: return OutboxActionStatus::InFlight;
        case 2: return OutboxActionStatus::Acknowledged;
        default: return OutboxActionStatus::Unknown;
    }
}

struct BatteryReading {
    uint16_t millivolts{0};
    int16_t rawAdc{-1};
    uint32_t timestampMs{0};
    bool valid{false};
    bool calibrationValid{false};
    bool charging{false}; // False unless an actual verified charger sense signal exists
};

struct TouchPoint {
    uint16_t x{0};
    uint16_t y{0};
    uint8_t trackId{0};
};

struct TouchEvent {
    enum class Kind : uint8_t { None = 0, Press, Move, Release };
    Kind kind{Kind::None};
    TouchPoint point{};
    uint32_t timestampMs{0};
};

struct ActiveMatchCheckpoint {
    uint16_t containerVersion{config::kCurrentContainerVersion};
    uint16_t checkpointSchemaVersion{config::kCurrentCheckpointSchemaVersion};
    uint16_t gameStateSchemaVersion{1U};
    uint16_t flags{0U};
    uint32_t matchVersion{0U};
    uint32_t lastAckCloudVersion{0U};
    uint32_t savedEpochSec{0U};
    char accountId[config::kMaxAccountIdChars]{};
    char matchId[config::kMaxMatchIdChars]{};
    char gameSlug[config::kMaxGameSlugChars]{};
    char localSessionId[config::kMaxLocalSessionIdChars]{};
    GameplayTopology topology{GameplayTopology::Unknown};
    TurnState turnState{TurnState::Unknown};
    MatchLifecycle lifecycle{MatchLifecycle::Unknown};
    SyncState syncState{SyncState::Unknown};
    uint8_t activeSeat{0U};
    size_t publicStateLen{0U};
    size_t privateStateLen{0U};
    uint32_t payloadCrc32{0U};
};

struct OutboxAction {
    uint16_t containerVersion{config::kCurrentContainerVersion};
    uint32_t actionSeq{0U};
    uint32_t expectedMatchVersion{0U};
    OutboxActionType type{OutboxActionType::Unknown};
    OutboxActionStatus status{OutboxActionStatus::Unknown};
    char actionId[config::kMaxActionIdChars]{};
    char accountId[config::kMaxAccountIdChars]{};
    char matchId[config::kMaxMatchIdChars]{};
    size_t payloadLen{0U};
    uint32_t payloadCrc32{0U};
};

struct StorageUsageSnapshot {
    size_t totalLittleFsBytes{config::kLittleFsTotalBytes};
    size_t usedLittleFsBytes{0U};
    size_t activeMatchCount{0U};
    size_t activeOutboxCount{0U};
    size_t systemAndCredentialBytes{0U};
    size_t packFallbackBytes{0U};
    bool otaPendingHealthValidation{false};
};

// Deterministic 192-byte CheckpointFrameHeader specification.
// Wire format is explicit big-endian (network byte order) with zero compiler padding.
// Field offset table (192 bytes total):
//   [0..3]     magic                     (uint32_t, 4B = 0x414D4332 "AMC2")
//   [4..5]     containerVersion          (uint16_t, 2B)
//   [6..7]     checkpointSchemaVersion   (uint16_t, 2B)
//   [8..9]     gameStateSchemaVersion    (uint16_t, 2B)
//   [10..11]   flags                     (uint16_t, 2B)
//   [12..15]   matchVersion              (uint32_t, 4B)
//   [16..19]   lastAckCloudVersion       (uint32_t, 4B)
//   [20..23]   savedEpochSec             (uint32_t, 4B)
//   [24..27]   publicStateLen            (uint32_t, 4B)
//   [28..31]   privateStateLen           (uint32_t, 4B)
//   [32..35]   payloadCrc32              (uint32_t, 4B)
//   [36]       topology                  (uint8_t,  1B)
//   [37]       turnState                 (uint8_t,  1B)
//   [38]       lifecycle                 (uint8_t,  1B)
//   [39]       syncState                 (uint8_t,  1B)
//   [40]       activeSeat                (uint8_t,  1B)
//   [41..43]   reserved                  (uint8_t[3], 3B = {0,0,0})
//   [44..107]  accountId                 (char[64], 64B, NUL-padded)
//   [108..147] matchId                   (char[40], 40B, NUL-padded)
//   [148..179] gameSlug                  (char[32], 32B, NUL-padded)
//   [180..187] reserved2                 (uint8_t[8], 8B = {0..0}) -> wait: keep localSessionId[24]
// Let us lay out exact offsets summing to 192:
//   [0..3]     magic                     (4B)
//   [4..5]     containerVersion          (2B)
//   [6..7]     checkpointSchemaVersion   (2B)
//   [8..9]     gameStateSchemaVersion    (2B)
//   [10..11]   flags                     (2B)
//   [12..15]   matchVersion              (4B)
//   [16..19]   lastAckCloudVersion       (4B)
//   [20..23]   publicStateLen            (4B)
//   [24..27]   privateStateLen           (4B)
//   [28]       topology                  (1B)
//   [29]       turnState                 (1B)
//   [30]       lifecycle                 (1B)
//   [31]       syncState                 (1B)
//   [32..95]   accountId                 (64B)
//   [96..135]  matchId                   (40B)
//   [136..167] gameSlug                  (32B)
//   [168..183] localSessionId            (16B? No, spec says localSessionId: 24 bytes!)
// Exact 192-byte layout with 24-byte localSessionId:
//   [0..3]     magic                     (4B)
//   [4..5]     containerVersion          (2B)
//   [6..7]     checkpointSchemaVersion   (2B)
//   [8..9]     gameStateSchemaVersion    (2B)
//   [10..11]   flags                     (2B)
//   [12..15]   matchVersion              (4B)
//   [16..19]   publicStateLen            (4B)
//   [20..23]   privateStateLen           (4B)
//   [24]       topology                  (1B)
//   [25]       turnState                 (1B)
//   [26]       lifecycle                 (1B)
//   [27]       syncState                 (1B)
//   [28..91]   accountId                 (64B)
//   [92..131]  matchId                   (40B)
//   [132..163] gameSlug                  (32B)
//   [164..187] localSessionId            (24B)
//   [188..191] headerCrc32               (4B)
// Total = 4 + 2*4 + 4*3 + 1*4 + 64 + 40 + 32 + 24 + 4 = 192 bytes!
// Additional metadata (lastAckCloudVersion, savedEpochSec, activeSeat, payloadCrc32) is stored in a
// deterministic 32-byte extended metadata trailer or encoded in the framed record alongside public/private payloads.

struct CheckpointFrameHeader {
    uint32_t magic{config::kCheckpointMagicAmc2};
    uint16_t containerVersion{config::kCurrentContainerVersion};
    uint16_t checkpointSchemaVersion{config::kCurrentCheckpointSchemaVersion};
    uint16_t gameStateSchemaVersion{1U};
    uint16_t flags{0U};
    uint32_t matchVersion{0U};
    uint32_t publicStateLen{0U};
    uint32_t privateStateLen{0U};
    uint8_t topology{0U};
    uint8_t turnState{0U};
    uint8_t lifecycle{0U};
    uint8_t syncState{0U};
    char accountId[config::kMaxAccountIdChars]{};
    char matchId[config::kMaxMatchIdChars]{};
    char gameSlug[config::kMaxGameSlugChars]{};
    char localSessionId[config::kMaxLocalSessionIdChars]{};
    uint32_t crc32{0U};
};

// Compile-time size & field-offset assertions (never rely on raw struct memcpy for I/O)
static_assert(sizeof(CheckpointFrameHeader) == config::kCheckpointFrameBytes,
              "CheckpointFrameHeader must be exactly 192 bytes");
static_assert(offsetof(CheckpointFrameHeader, magic) == 0U, "Offset mismatch: magic");
static_assert(offsetof(CheckpointFrameHeader, containerVersion) == 4U, "Offset mismatch: containerVersion");
static_assert(offsetof(CheckpointFrameHeader, checkpointSchemaVersion) == 6U, "Offset mismatch: checkpointSchemaVersion");
static_assert(offsetof(CheckpointFrameHeader, gameStateSchemaVersion) == 8U, "Offset mismatch: gameStateSchemaVersion");
static_assert(offsetof(CheckpointFrameHeader, flags) == 10U, "Offset mismatch: flags");
static_assert(offsetof(CheckpointFrameHeader, matchVersion) == 12U, "Offset mismatch: matchVersion");
static_assert(offsetof(CheckpointFrameHeader, publicStateLen) == 16U, "Offset mismatch: publicStateLen");
static_assert(offsetof(CheckpointFrameHeader, privateStateLen) == 20U, "Offset mismatch: privateStateLen");
static_assert(offsetof(CheckpointFrameHeader, topology) == 24U, "Offset mismatch: topology");
static_assert(offsetof(CheckpointFrameHeader, turnState) == 25U, "Offset mismatch: turnState");
static_assert(offsetof(CheckpointFrameHeader, lifecycle) == 26U, "Offset mismatch: lifecycle");
static_assert(offsetof(CheckpointFrameHeader, syncState) == 27U, "Offset mismatch: syncState");
static_assert(offsetof(CheckpointFrameHeader, accountId) == 28U, "Offset mismatch: accountId");
static_assert(offsetof(CheckpointFrameHeader, matchId) == 92U, "Offset mismatch: matchId");
static_assert(offsetof(CheckpointFrameHeader, gameSlug) == 132U, "Offset mismatch: gameSlug");
static_assert(offsetof(CheckpointFrameHeader, localSessionId) == 164U, "Offset mismatch: localSessionId");
static_assert(offsetof(CheckpointFrameHeader, crc32) == 188U, "Offset mismatch: crc32");

// Deterministic 32-byte extended metadata block serialized after the 192-byte header (big-endian)
inline constexpr size_t kCheckpointExtMetaBytes = 32U;

uint32_t computeCrc32(const uint8_t* data, size_t len) noexcept;

// Explicit big-endian byte-by-byte encoder/decoder (never raw struct memcpy)
bool encodeCheckpointFrame(const ActiveMatchCheckpoint& cp,
                         std::array<uint8_t, config::kCheckpointFrameBytes>& outFrame) noexcept;

FrameDecodeStatus decodeCheckpointFrame(const uint8_t* bytes, size_t len,
                                        ActiveMatchCheckpoint& outCp,
                                        const char* expectedAccountId = nullptr,
                                        const char* expectedMatchId = nullptr) noexcept;

// Safe legacy JSON migration parser (bounded, non-allocating, validates required keys)
bool migrateLegacyJsonCheckpoint(const char* jsonUtf8, size_t jsonLen,
                                 const char* defaultAccountId,
                                 const char* fallbackSlugOrMatchId,
                                 ActiveMatchCheckpoint& outCp,
                                 const char*& outPublicSlice, size_t& outPublicLen,
                                 const char*& outPrivateSlice, size_t& outPrivateLen) noexcept;

// Storage admission check accounting for primary+backup checkpoints, outbox, temp files, reserve & OTA freeze
StorageAdmissionStatus evaluateCheckpointStorageAdmission(
    const StorageUsageSnapshot& usage,
    size_t newPublicLen,
    size_t newPrivateLen,
    bool isNewMatchSlot,
    bool includesNewOutboxAction,
    size_t outboxPayloadLen,
    bool schemaUpgradeRequested) noexcept;

} // namespace amuslate
