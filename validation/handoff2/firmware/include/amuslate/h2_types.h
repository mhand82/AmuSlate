#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
namespace amuslate {
inline constexpr uint32_t kAmc2Magic=0x414D4332U,kAmcpLegacyMagic=0x414D4350U;
inline constexpr uint16_t kAmc2ContainerVer=2U,kAmc2CheckpointVer=2U,kAmc2GameStateVer=1U;
inline constexpr size_t kAmc2HeaderSize=192U,kAmc2ExtSize=32U,kMaxAcctLen=63U,kMaxMatchLen=39U,kMaxActionLen=64U,kMaxSlugLen=31U,kMaxSessLen=23U,kMaxJwtLen=1024U,kMaxRefreshLen=512U,kMaxDeviceTokLen=256U,kMaxConcurrentMatches=8U,kMaxOutboxEntries=12U;
inline constexpr uint32_t kMaxOutboxBytes=26624U,kMaxPublicBytes=16384U,kMaxPrivateBytes=8192U,kLittleFsReserveBytes=131072U,kScratchArenaBytes=28672U,kGrayPageSize=16000U,kGrayPages=6U,kGrayRowsPerPage=80U;
inline bool isH2CanonicalUuid(std::string_view value) {
    if (value.size() != 36) return false;
    for (size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        const bool separator = i == 8 || i == 13 || i == 18 || i == 23;
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (separator ? c != '-' : !hex) return false;
    }
    return value != "00000000-0000-0000-0000-000000000000";
}
enum class Status:uint8_t {Ok,NotMounted,NotFound,Corrupted,BadCrc,BadVersion,TooLarge,NoSpace,BadArg,AccountMismatch,PathTraversal,OtaFreeze,NoMedia,IoFail,AuthRequired};
enum class JournalState:uint8_t {None,Prepared,Committed};
enum class OutboxState:uint8_t {Pending,StaleConflict,Acknowledged,Corrupted};
enum class CleanupOp:uint8_t {LogoutKeepSaves,RemoveAccountFromConsole,UnpairDevice,TransferOwnership,PrepAccountDeletion,FactoryReset};
struct Checkpoint {std::string ownerAccountId,matchId,gameSlug,sessionId; uint16_t containerVer=kAmc2ContainerVer,checkpointVer=kAmc2CheckpointVer,gameStateVer=kAmc2GameStateVer,activeSeat=0; int32_t stateVersion=1,ackedCloudVersion=0; uint64_t epochSec=0; uint8_t topology=0,turnState=0,lifecycle=1,syncState=0; std::string publicJson,privateJson;};
struct OutboxItem {std::string ownerAccountId,matchId,actionId; uint8_t actionType=1; OutboxState state=OutboxState::Pending; int32_t expectedVersion=0,lastError=0; uint64_t createdEpochSec=0; std::string payloadJson;};
struct AckInfo {std::string ownerAccountId,matchId,actionId; int32_t serverVersion=0; uint16_t activeSeat=0; bool accepted=false,stale40001=false;};
struct RtcResume {uint32_t magic=0x52544332U,crc32=0; bool valid=false,guest=false,unlocked=false,silentRestore=false; char accountId[kMaxAcctLen+1]{},matchId[kMaxMatchLen+1]{},sessionId[kMaxSessLen+1]{}; int32_t stateVersion=0;};
struct CloudSyncRecord {std::string ownerAccountId,gameId,saveId; uint32_t schemaVer=1; uint64_t localRev=0,cloudRev=0; bool conflict=false,hasPrivate=false;};
struct AdmissionInfo {bool ok=false; Status code=Status::Ok; uint64_t neededBytes=0,usableBytes=0;};
struct BootReport {bool ok=false,canPlay=false,silentRestored=false; JournalState priorJournal=JournalState::None; Status code=Status::Ok; std::string matchId;};
}
