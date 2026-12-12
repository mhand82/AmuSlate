#pragma once
#include <cstddef>
#include <cstdint>
#include "amuslate_types.h"

namespace amuslate::storage {

enum class StorageNamespace : uint8_t {
    Checkpoint = 0,
    Outbox,
    AccountAuth,
    TxJournal,
    OtaStaging,
    ContentPack
};

enum class RecoveryStatus : uint8_t {
    Clean = 0,
    RecoveredIdempotent,
    RequiresReauth,
    FailedIncomplete
};

enum class AckReconcileResult : uint8_t {
    Reconciled = 0,
    StaleVersionConflict,
    InvalidActionId,
    AccountMismatch,
    PersistenceFailure
};

// Shared persistence & transaction recovery contract (/sys/tx_journal.bin).
// Gameplay remains gated until recovery completes with Clean or RecoveredIdempotent.
// Backward-compatible persistence during pending OTA health validation preserves pre-OTA saves
// read-only and blocks incompatible schema migrations until OTA health validation completes.
class StorageRepository {
public:
    virtual ~StorageRepository() = default;

    virtual RecoveryStatus begin(const char* activeAccountId) = 0;
    virtual bool isGameplayPermitted() const noexcept = 0;

    virtual void setOtaPendingHealthValidation(bool pending) noexcept = 0;
    virtual bool isOtaPendingHealthValidation() const noexcept = 0;

    virtual StorageAdmissionStatus checkCommitAdmission(const char* accountId,
                                                        const ActiveMatchCheckpoint& checkpoint,
                                                        const OutboxAction* actionOrNull,
                                                        bool schemaUpgradeRequested) const = 0;

    virtual bool commitCheckpointAndOutbox(const char* accountId,
                                           const ActiveMatchCheckpoint& checkpoint,
                                           const uint8_t* publicPayload,
                                           const uint8_t* privatePayload,
                                           const OutboxAction* actionOrNull,
                                           const uint8_t* actionPayload) = 0;

    virtual AckReconcileResult reconcileServerAck(const char* accountId,
                                                  const char* matchId,
                                                  const char* actionId,
                                                  uint32_t serverMatchVersion,
                                                  bool acked) = 0;

    virtual bool readBlob(StorageNamespace ns, const char* accountId, const char* path,
                          uint8_t* outBuf, size_t bufCap, size_t& outLen) = 0;

    virtual bool writeAtomicBlob(StorageNamespace ns, const char* accountId, const char* path,
                                 const uint8_t* data, size_t len) = 0;
};

} // namespace amuslate::storage
