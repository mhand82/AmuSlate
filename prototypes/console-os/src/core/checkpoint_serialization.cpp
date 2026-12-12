#include "amuslate/amuslate_types.h"
#include <algorithm>
#include <cstring>

namespace amuslate {

namespace {

constexpr uint32_t readBe32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
           static_cast<uint32_t>(p[3]);
}

constexpr uint16_t readBe16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) |
                                 static_cast<uint16_t>(p[1]));
}

constexpr void writeBe32(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 24) & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 16) & 0xFFU);
    p[2] = static_cast<uint8_t>((v >> 8) & 0xFFU);
    p[3] = static_cast<uint8_t>(v & 0xFFU);
}

constexpr void writeBe16(uint8_t* p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 8) & 0xFFU);
    p[1] = static_cast<uint8_t>(v & 0xFFU);
}

bool validateAndCopyFixedString(const uint8_t* src, size_t fieldCap, char* dst) noexcept {
    size_t nulIdx = fieldCap;
    for (size_t i = 0; i < fieldCap; ++i) {
        if (src[i] == 0U) {
            nulIdx = i;
            break;
        }
        // Reject ASCII control chars in identifiers
        if (src[i] < 0x20U || src[i] == 0x7FU) {
            return false;
        }
    }
    if (nulIdx == fieldCap) {
        // Not NUL-terminated within bounded field
        return false;
    }
    // Enforce deterministic zero-padding after first NUL
    for (size_t i = nulIdx + 1U; i < fieldCap; ++i) {
        if (src[i] != 0U) {
            return false;
        }
    }
    std::memset(dst, 0, fieldCap);
    if (nulIdx > 0U) {
        std::memcpy(dst, src, nulIdx);
    }
    return true;
}

bool writeFixedString(const char* src, size_t fieldCap, uint8_t* dst) noexcept {
    std::memset(dst, 0, fieldCap);
    if (!src) return true;
    size_t len = 0U;
    while (len < fieldCap && src[len] != '\0') {
        const uint8_t c = static_cast<uint8_t>(src[len]);
        if (c < 0x20U || c == 0x7FU) return false;
        ++len;
    }
    if (len >= fieldCap) {
        return false; // Must fit NUL terminator inside fieldCap
    }
    if (len > 0U) {
        std::memcpy(dst, src, len);
    }
    return true;
}

bool isValidTopology(uint8_t v) noexcept {
    return v >= static_cast<uint8_t>(GameplayTopology::Unknown) &&
           v <= static_cast<uint8_t>(GameplayTopology::LiveRoom);
}

bool isValidTurnState(uint8_t v) noexcept {
    return v >= static_cast<uint8_t>(TurnState::Unknown) &&
           v <= static_cast<uint8_t>(TurnState::Resolved);
}

bool isValidLifecycle(uint8_t v) noexcept {
    return v >= static_cast<uint8_t>(MatchLifecycle::Unknown) &&
           v <= static_cast<uint8_t>(MatchLifecycle::Abandoned);
}

bool isValidSyncState(uint8_t v) noexcept {
    return v >= static_cast<uint8_t>(SyncState::Unknown) &&
           v <= static_cast<uint8_t>(SyncState::Conflict);
}

// Lightweight bounded JSON string/uint extractor for legacy /saves/*.json migration
bool extractJsonStringSlice(const char* json, size_t jsonLen, const char* key,
                            const char*& outStart, size_t& outLen) noexcept {
    outStart = nullptr;
    outLen = 0U;
    const size_t keyLen = std::strlen(key);
    for (size_t i = 0; i + keyLen + 3U < jsonLen; ++i) {
        if (json[i] == '"' && std::memcmp(json + i + 1U, key, keyLen) == 0 && json[i + 1U + keyLen] == '"') {
            size_t pos = i + 2U + keyLen;
            while (pos < jsonLen && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
                ++pos;
            }
            if (pos >= jsonLen || json[pos] != ':') continue;
            ++pos;
            while (pos < jsonLen && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
                ++pos;
            }
            if (pos >= jsonLen || json[pos] != '"') return false;
            ++pos;
            const size_t valStart = pos;
            while (pos < jsonLen) {
                if (json[pos] == '\\') {
                    pos += 2U;
                    continue;
                }
                if (json[pos] == '"') {
                    outStart = json + valStart;
                    outLen = pos - valStart;
                    return true;
                }
                ++pos;
            }
            return false;
        }
    }
    return false;
}

bool extractJsonObjectSlice(const char* json, size_t jsonLen, const char* key,
                            const char*& outStart, size_t& outLen) noexcept {
    outStart = nullptr;
    outLen = 0U;
    const size_t keyLen = std::strlen(key);
    for (size_t i = 0; i + keyLen + 3U < jsonLen; ++i) {
        if (json[i] == '"' && std::memcmp(json + i + 1U, key, keyLen) == 0 && json[i + 1U + keyLen] == '"') {
            size_t pos = i + 2U + keyLen;
            while (pos < jsonLen && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
                ++pos;
            }
            if (pos >= jsonLen || json[pos] != ':') continue;
            ++pos;
            while (pos < jsonLen && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
                ++pos;
            }
            if (pos >= jsonLen || json[pos] != '{') return false;
            const size_t objStart = pos;
            int depth = 0;
            bool inStr = false;
            while (pos < jsonLen) {
                const char c = json[pos];
                if (inStr) {
                    if (c == '\\') {
                        pos += 2U;
                        continue;
                    }
                    if (c == '"') inStr = false;
                } else {
                    if (c == '"') inStr = true;
                    else if (c == '{') ++depth;
                    else if (c == '}') {
                        --depth;
                        if (depth == 0) {
                            outStart = json + objStart;
                            outLen = (pos - objStart) + 1U;
                            return true;
                        }
                    }
                }
                ++pos;
            }
            return false;
        }
    }
    return false;
}

bool extractJsonUint32(const char* json, size_t jsonLen, const char* key, uint32_t& outVal) noexcept {
    outVal = 0U;
    const size_t keyLen = std::strlen(key);
    for (size_t i = 0; i + keyLen + 3U < jsonLen; ++i) {
        if (json[i] == '"' && std::memcmp(json + i + 1U, key, keyLen) == 0 && json[i + 1U + keyLen] == '"') {
            size_t pos = i + 2U + keyLen;
            while (pos < jsonLen && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
                ++pos;
            }
            if (pos >= jsonLen || json[pos] != ':') continue;
            ++pos;
            while (pos < jsonLen && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
                ++pos;
            }
            if (pos >= jsonLen || json[pos] < '0' || json[pos] > '9') return false;
            uint64_t acc = 0ULL;
            while (pos < jsonLen && json[pos] >= '0' && json[pos] <= '9') {
                acc = acc * 10ULL + static_cast<uint64_t>(json[pos] - '0');
                if (acc > 0xFFFFFFFFULL) return false;
                ++pos;
            }
            outVal = static_cast<uint32_t>(acc);
            return true;
        }
    }
    return false;
}

} // namespace

uint32_t computeCrc32(const uint8_t* data, size_t len) noexcept {
    if (!data && len > 0U) return 0U;
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1U)));
            crc = (crc >> 1U) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

bool encodeCheckpointFrame(const ActiveMatchCheckpoint& cp,
                         std::array<uint8_t, config::kCheckpointFrameBytes>& outFrame) noexcept {
    outFrame.fill(0U);

    if (cp.publicStateLen > config::kMaxPublicGameplayStateBytes ||
        cp.privateStateLen > config::kMaxPrivateGameplayStateBytes) {
        return false;
    }
    if (cp.accountId[0] == '\0' || cp.matchId[0] == '\0') {
        return false;
    }

    if (cp.containerVersion != config::kCurrentContainerVersion ||
        cp.checkpointSchemaVersion < config::kMinCompatibleCheckpointSchemaVersion ||
        cp.checkpointSchemaVersion > config::kCurrentCheckpointSchemaVersion ||
        !isValidTopology(static_cast<uint8_t>(cp.topology)) ||
        !isValidTurnState(static_cast<uint8_t>(cp.turnState)) ||
        !isValidLifecycle(static_cast<uint8_t>(cp.lifecycle)) ||
        !isValidSyncState(static_cast<uint8_t>(cp.syncState))) return false;

    writeBe32(outFrame.data() + 0U, config::kCheckpointMagicAmc2);
    writeBe16(outFrame.data() + 4U, cp.containerVersion);
    writeBe16(outFrame.data() + 6U, cp.checkpointSchemaVersion);
    writeBe16(outFrame.data() + 8U, cp.gameStateSchemaVersion);
    writeBe16(outFrame.data() + 10U, cp.flags);
    writeBe32(outFrame.data() + 12U, cp.matchVersion);
    writeBe32(outFrame.data() + 16U, static_cast<uint32_t>(cp.publicStateLen));
    writeBe32(outFrame.data() + 20U, static_cast<uint32_t>(cp.privateStateLen));

    outFrame[24U] = static_cast<uint8_t>(cp.topology);
    outFrame[25U] = static_cast<uint8_t>(cp.turnState);
    outFrame[26U] = static_cast<uint8_t>(cp.lifecycle);
    outFrame[27U] = static_cast<uint8_t>(cp.syncState);

    if (!writeFixedString(cp.accountId, config::kMaxAccountIdChars, outFrame.data() + 28U) ||
        !writeFixedString(cp.matchId, config::kMaxMatchIdChars, outFrame.data() + 92U) ||
        !writeFixedString(cp.gameSlug, config::kMaxGameSlugChars, outFrame.data() + 132U) ||
        !writeFixedString(cp.localSessionId, config::kMaxLocalSessionIdChars, outFrame.data() + 164U)) {
        outFrame.fill(0U);
        return false;
    }

    // CRC32 covers bytes [0..187] with CRC field [188..191] explicitly zeroed
    writeBe32(outFrame.data() + 188U, 0U);
    const uint32_t crc = computeCrc32(outFrame.data(), 188U);
    writeBe32(outFrame.data() + 188U, crc);
    return true;
}

FrameDecodeStatus decodeCheckpointFrame(const uint8_t* bytes, size_t len,
                                        ActiveMatchCheckpoint& outCp,
                                        const char* expectedAccountId,
                                        const char* expectedMatchId) noexcept {
    outCp = ActiveMatchCheckpoint{};
    if (!bytes) return FrameDecodeStatus::MalformedHeaderFields;

    if (len >= 4U) {
        const uint32_t magic = readBe32(bytes);
        if (magic == config::kLegacyCheckpointMagicAmcp && len == config::kLegacyCheckpointFrameBytes) {
            return FrameDecodeStatus::Legacy128DetectedRequiresMigration;
        }
        if (magic != config::kCheckpointMagicAmc2) {
            return FrameDecodeStatus::InvalidMagic;
        }
    }

    if (len != config::kCheckpointFrameBytes) {
        return FrameDecodeStatus::MalformedHeaderFields;
    }

    // Verify CRC32 over bytes [0..187] (CRC field excluded / zeroed during calculation)
    const uint32_t storedCrc = readBe32(bytes + 188U);
    std::array<uint8_t, config::kCheckpointFrameBytes> verifyBuf{};
    std::memcpy(verifyBuf.data(), bytes, config::kCheckpointFrameBytes);
    writeBe32(verifyBuf.data() + 188U, 0U);
    const uint32_t computedCrc = computeCrc32(verifyBuf.data(), 188U);
    if (storedCrc != computedCrc) {
        return FrameDecodeStatus::CrcMismatch;
    }

    const uint16_t containerVer = readBe16(bytes + 4U);
    const uint16_t checkpointVer = readBe16(bytes + 6U);
    const uint16_t gameStateVer = readBe16(bytes + 8U);
    const uint16_t flags = readBe16(bytes + 10U);
    const uint32_t matchVersion = readBe32(bytes + 12U);
    const uint32_t publicLen = readBe32(bytes + 16U);
    const uint32_t privateLen = readBe32(bytes + 20U);

    if (containerVer != config::kCurrentContainerVersion) {
        return FrameDecodeStatus::UnsupportedContainerVersion;
    }
    if (checkpointVer < config::kMinCompatibleCheckpointSchemaVersion ||
        checkpointVer > config::kCurrentCheckpointSchemaVersion) {
        return FrameDecodeStatus::UnsupportedCheckpointSchema;
    }
    if (publicLen > config::kMaxPublicGameplayStateBytes ||
        privateLen > config::kMaxPrivateGameplayStateBytes) {
        return FrameDecodeStatus::PayloadLengthExceeded;
    }

    const uint8_t topoRaw = bytes[24U];
    const uint8_t turnRaw = bytes[25U];
    const uint8_t lifeRaw = bytes[26U];
    const uint8_t syncRaw = bytes[27U];
    if (!isValidTopology(topoRaw) || !isValidTurnState(turnRaw) ||
        !isValidLifecycle(lifeRaw) || !isValidSyncState(syncRaw)) {
        return FrameDecodeStatus::InvalidEnumValue;
    }

    if (!validateAndCopyFixedString(bytes + 28U, config::kMaxAccountIdChars, outCp.accountId) ||
        !validateAndCopyFixedString(bytes + 92U, config::kMaxMatchIdChars, outCp.matchId) ||
        !validateAndCopyFixedString(bytes + 132U, config::kMaxGameSlugChars, outCp.gameSlug) ||
        !validateAndCopyFixedString(bytes + 164U, config::kMaxLocalSessionIdChars, outCp.localSessionId)) {
        outCp = ActiveMatchCheckpoint{};
        return FrameDecodeStatus::StringNotTerminatedOrOverflow;
    }

    if (outCp.accountId[0] == '\0' || outCp.matchId[0] == '\0') {
        outCp = ActiveMatchCheckpoint{};
        return FrameDecodeStatus::IdentityMismatch;
    }

    if (expectedAccountId && expectedAccountId[0] != '\0' &&
        std::strcmp(outCp.accountId, expectedAccountId) != 0) {
        outCp = ActiveMatchCheckpoint{};
        return FrameDecodeStatus::IdentityMismatch;
    }
    if (expectedMatchId && expectedMatchId[0] != '\0' &&
        std::strcmp(outCp.matchId, expectedMatchId) != 0) {
        outCp = ActiveMatchCheckpoint{};
        return FrameDecodeStatus::IdentityMismatch;
    }

    outCp.containerVersion = containerVer;
    outCp.checkpointSchemaVersion = checkpointVer;
    outCp.gameStateSchemaVersion = gameStateVer;
    outCp.flags = flags;
    outCp.matchVersion = matchVersion;
    outCp.publicStateLen = publicLen;
    outCp.privateStateLen = privateLen;
    outCp.topology = static_cast<GameplayTopology>(topoRaw);
    outCp.turnState = static_cast<TurnState>(turnRaw);
    outCp.lifecycle = static_cast<MatchLifecycle>(lifeRaw);
    outCp.syncState = static_cast<SyncState>(syncRaw);
    return FrameDecodeStatus::Ok;
}

bool migrateLegacyJsonCheckpoint(const char* jsonUtf8, size_t jsonLen,
                                 const char* defaultAccountId,
                                 const char* fallbackSlugOrMatchId,
                                 ActiveMatchCheckpoint& outCp,
                                 const char*& outPublicSlice, size_t& outPublicLen,
                                 const char*& outPrivateSlice, size_t& outPrivateLen) noexcept {
    outCp = ActiveMatchCheckpoint{};
    outPublicSlice = nullptr;
    outPublicLen = 0U;
    outPrivateSlice = nullptr;
    outPrivateLen = 0U;

    if (!jsonUtf8 || jsonLen < 2U || jsonLen > 32768U) return false;
    if (!defaultAccountId || defaultAccountId[0] == '\0') return false;

    // Require balanced outer braces
    if (jsonUtf8[0] != '{' || jsonUtf8[jsonLen - 1U] != '}') return false;

    const char* pubPtr = nullptr;
    size_t pubLen = 0U;
    if (!extractJsonObjectSlice(jsonUtf8, jsonLen, "public_state", pubPtr, pubLen)) {
        if (!extractJsonObjectSlice(jsonUtf8, jsonLen, "publicState", pubPtr, pubLen)) {
            return false;
        }
    }
    if (pubLen > config::kMaxPublicGameplayStateBytes) return false;

    const char* privPtr = nullptr;
    size_t privLen = 0U;
    if (!extractJsonObjectSlice(jsonUtf8, jsonLen, "private_state", privPtr, privLen)) {
        (void)extractJsonObjectSlice(jsonUtf8, jsonLen, "privateState", privPtr, privLen);
    }
    if (privLen > config::kMaxPrivateGameplayStateBytes) return false;

    uint32_t ver = 0U;
    if (!extractJsonUint32(jsonUtf8, jsonLen, "version", ver)) {
        (void)extractJsonUint32(jsonUtf8, jsonLen, "state_version", ver);
    }

    const char* matchStr = nullptr;
    size_t matchStrLen = 0U;
    if (!extractJsonStringSlice(jsonUtf8, jsonLen, "match_id", matchStr, matchStrLen)) {
        (void)extractJsonStringSlice(jsonUtf8, jsonLen, "matchId", matchStr, matchStrLen);
    }

    const char* slugStr = nullptr;
    size_t slugStrLen = 0U;
    if (!extractJsonStringSlice(jsonUtf8, jsonLen, "game_slug", slugStr, slugStrLen)) {
        (void)extractJsonStringSlice(jsonUtf8, jsonLen, "gameId", slugStr, slugStrLen);
    }

    const char* acctStr = nullptr;
    size_t acctStrLen = 0U;
    if (!extractJsonStringSlice(jsonUtf8, jsonLen, "owner_user_id", acctStr, acctStrLen)) {
        (void)extractJsonStringSlice(jsonUtf8, jsonLen, "account_id", acctStr, acctStrLen);
    }

    if (acctStr && acctStrLen > 0U) {
        if (acctStrLen >= config::kMaxAccountIdChars) return false;
        std::memcpy(outCp.accountId, acctStr, acctStrLen);
        outCp.accountId[acctStrLen] = '\0';
        if (std::strcmp(outCp.accountId, defaultAccountId) != 0) {
            return false; // Account isolation: never adopt another user's legacy save
        }
    } else {
        if (std::strlen(defaultAccountId) >= config::kMaxAccountIdChars) return false;
        std::strcpy(outCp.accountId, defaultAccountId);
    }

    if (matchStr && matchStrLen > 0U) {
        if (matchStrLen >= config::kMaxMatchIdChars) return false;
        std::memcpy(outCp.matchId, matchStr, matchStrLen);
        outCp.matchId[matchStrLen] = '\0';
    } else if (fallbackSlugOrMatchId && fallbackSlugOrMatchId[0] != '\0') {
        if (std::strlen(fallbackSlugOrMatchId) >= config::kMaxMatchIdChars) return false;
        std::strcpy(outCp.matchId, fallbackSlugOrMatchId);
    } else {
        return false;
    }

    if (slugStr && slugStrLen > 0U && slugStrLen < config::kMaxGameSlugChars) {
        std::memcpy(outCp.gameSlug, slugStr, slugStrLen);
        outCp.gameSlug[slugStrLen] = '\0';
    } else if (fallbackSlugOrMatchId && std::strlen(fallbackSlugOrMatchId) < config::kMaxGameSlugChars) {
        std::strcpy(outCp.gameSlug, fallbackSlugOrMatchId);
    }

    outCp.containerVersion = config::kCurrentContainerVersion;
    outCp.checkpointSchemaVersion = config::kCurrentCheckpointSchemaVersion;
    outCp.gameStateSchemaVersion = 1U;
    outCp.matchVersion = ver;
    outCp.topology = GameplayTopology::SoloLocal;
    outCp.turnState = TurnState::LocalTurn;
    outCp.lifecycle = MatchLifecycle::Active;
    outCp.syncState = SyncState::LocalOnly;
    outCp.publicStateLen = pubLen;
    outCp.privateStateLen = privLen;

    outPublicSlice = pubPtr;
    outPublicLen = pubLen;
    outPrivateSlice = privPtr;
    outPrivateLen = privLen;
    return true;
}

StorageAdmissionStatus evaluateCheckpointStorageAdmission(
    const StorageUsageSnapshot& usage,
    size_t newPublicLen,
    size_t newPrivateLen,
    bool isNewMatchSlot,
    bool includesNewOutboxAction,
    size_t outboxPayloadLen,
    bool schemaUpgradeRequested) noexcept {
    if (usage.otaPendingHealthValidation && schemaUpgradeRequested) {
        return StorageAdmissionStatus::OtaPendingHealthFreeze;
    }
    if (newPublicLen > config::kMaxPublicGameplayStateBytes ||
        newPrivateLen > config::kMaxPrivateGameplayStateBytes) {
        return StorageAdmissionStatus::PayloadBoundsExceeded;
    }
    if (isNewMatchSlot && usage.activeMatchCount >= config::kMaxConcurrentMatches) {
        return StorageAdmissionStatus::MaxMatchesExceeded;
    }
    if (includesNewOutboxAction && usage.activeOutboxCount >= config::kMaxOutboxEntries) {
        return StorageAdmissionStatus::MaxOutboxExceeded;
    }

    // Worst-case disk requirement for this atomic commit:
    // Primary framed checkpoint + backup copy + transient .tmp file + optional outbox action + index Slack
    const size_t framedRecordBytes =
        config::kCheckpointFrameBytes + kCheckpointExtMetaBytes + newPublicLen + newPrivateLen;
    // Primary + backup + transient .tmp during atomic rotation = 3x framedRecordBytes
    const size_t checkpointTransientAndDurableBytes = framedRecordBytes * 3U;
    // Consume a bounded budget rather than adding untrusted size_t values.
    size_t remaining = usage.totalLittleFsBytes;
    const size_t costs[] = {usage.usedLittleFsBytes, usage.systemAndCredentialBytes,
        usage.packFallbackBytes, checkpointTransientAndDurableBytes,
        config::kProtectedLittleFsReserveBytes, config::kLittleFsMetadataOverheadBytes,
        includesNewOutboxAction ? outboxPayloadLen : 0U,
        includesNewOutboxAction ? 512U : 0U};
    for (const size_t cost : costs) {
        if (cost > remaining) return StorageAdmissionStatus::ProtectedReserveViolation;
        remaining -= cost;
    }

    return StorageAdmissionStatus::Admitted;
}

} // namespace amuslate
