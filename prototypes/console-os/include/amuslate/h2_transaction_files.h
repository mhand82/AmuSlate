#pragma once
#include "h2_checkpoint_files.h"
#include <array>
#include <string_view>
namespace amuslate {
// Development component: single writer; callers must recover before exposing saves/outbox.
class H2TransactionFiles {
 H2DurableFiles& fs;
 static constexpr size_t limit= kMaxOutboxBytes+512;
 static bool id(const std::string& s,size_t n){if(s.empty()||s.size()>n)return false;for(char c:s)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'))return false;return true;}
 static void put(std::string& s,uint64_t v,unsigned n){while(n--)s.push_back(char(v>>(8*n)));}
 static uint64_t get(const std::string& s,size_t& p,unsigned n){uint64_t v=0;while(n--)v=(v<<8)|static_cast<unsigned char>(s[p++]);return v;}
 static uint32_t crc(const std::string& s,size_t n){uint32_t c=~0u;for(size_t i=0;i<n;i++){c^=static_cast<unsigned char>(s[i]);for(int j=0;j<8;j++)c=(c>>1)^(0xedb88320u & (0u-(c&1)));}return ~c;}
 static std::string slot(size_t i){return "/h2o_"+std::to_string(i);}
 static bool encode(const OutboxItem& action, std::string& record) {
  if (!id(action.ownerAccountId, kMaxAcctLen) || !id(action.matchId, kMaxMatchLen) ||
      !id(action.actionId, kMaxActionLen) || action.payloadJson.size() > kMaxOutboxBytes ||
      action.expectedVersion < 0 ||
      (action.state != OutboxState::Pending && action.state != OutboxState::StaleConflict)) {
   return false;
  }
  record = "H2O2";
  record.reserve(33 + action.ownerAccountId.size() + action.matchId.size() +
                 action.actionId.size() + action.payloadJson.size());
  put(record, action.ownerAccountId.size(), 1);
  put(record, action.matchId.size(), 1);
  put(record, action.actionId.size(), 1);
  put(record, action.actionType, 1);
  put(record, action.expectedVersion, 4);
  put(record, action.createdEpochSec, 8);
  put(record, action.payloadJson.size(), 4);
  put(record, static_cast<uint8_t>(action.state), 1);
  put(record, static_cast<uint32_t>(action.lastError), 4);
  record.append(action.ownerAccountId).append(action.matchId).append(action.actionId)
        .append(action.payloadJson);
  put(record, crc(record, record.size()), 4);
  return true;
 }

 // The view borrows the validated record so metadata scans can skip a payload copy.
 static bool decodeMetadata(const std::string& record, OutboxItem& action,
                            std::string_view& payload) {
  const bool currentFormat = record.compare(0, 4, "H2O2") == 0;
  if (record.size() < (currentFormat ? 33U : 28U) || record.size() > limit ||
      (!currentFormat && record.compare(0, 4, "H2O1"))) return false;
  size_t position = record.size() - 4;
  if (get(record, position, 4) != crc(record, record.size() - 4)) return false;
  position = 4;
  const auto ownerSize = get(record, position, 1);
  const auto matchSize = get(record, position, 1);
  const auto actionSize = get(record, position, 1);
  action.actionType = get(record, position, 1);
  const auto version = get(record, position, 4);
  if (version > 0x7fffffff) return false;
  action.expectedVersion = version;
  action.createdEpochSec = get(record, position, 8);
  const auto payloadSize = get(record, position, 4);
  action.state = OutboxState::Pending;
  action.lastError = 0;
  if (currentFormat) {
   const auto state = get(record, position, 1);
   if (state > 1) return false;
   action.state = static_cast<OutboxState>(state);
   action.lastError = static_cast<int32_t>(get(record, position, 4));
  }
  if (payloadSize > kMaxOutboxBytes ||
      position + ownerSize + matchSize + actionSize + payloadSize + 4 != record.size()) return false;
  action.ownerAccountId.assign(record, position, ownerSize);
  position += ownerSize;
  action.matchId.assign(record, position, matchSize);
  position += matchSize;
  action.actionId.assign(record, position, actionSize);
  position += actionSize;
  if (!id(action.ownerAccountId, kMaxAcctLen) || !id(action.matchId, kMaxMatchLen) ||
      !id(action.actionId, kMaxActionLen)) return false;
  payload = std::string_view(record).substr(position, payloadSize);
  return true;
 }

 static bool decode(const std::string& record, OutboxItem& action) {
  std::string_view payload;
  if (!decodeMetadata(record, action, payload)) return false;
  action.payloadJson.assign(payload);
  return true;
 }

 Status locate(const OutboxItem& action, const std::string& record, size_t payloadBytes, size_t& target) {
  target = kMaxOutboxEntries;
  size_t total = 0;
  for (size_t index = 0; index < kMaxOutboxEntries; ++index) {
   const auto path = slot(index);
   if (!fs.exists(path)) {
    if (target == kMaxOutboxEntries) target = index;
    continue;
   }
   std::string stored;
   OutboxItem previous;
   std::string_view payload;
   if (!fs.read(path, stored, limit) || !decodeMetadata(stored, previous, payload)) {
    return Status::Corrupted;
   }
   if (previous.ownerAccountId == action.ownerAccountId && previous.actionId == action.actionId) {
    if (stored != record) return Status::BadArg;
    target = index;
    return Status::Ok;
   }
   total += payload.size();
  }
  return target == kMaxOutboxEntries || total + payloadBytes > kMaxOutboxBytes
      ? Status::NoSpace : Status::Ok;
 }
 // The journal marker alone publishes these verified payloads. Until then,
 // recovery treats a partial payload as inactive staging.
 bool writeJournalPayload(const char* path, const std::string& record, size_t limitBytes) {
  return record.size() <= limitBytes && fs.write(path, record) && fs.verify(path, record, limitBytes);
 }
 Status admission(uint64_t bytes){uint64_t total=0,used=0;if(!fs.capacity(total,used)||used>total)return Status::IoFail;const uint64_t reserve=kLittleFsReserveBytes+65536ULL;return total-used<reserve||bytes>total-used-reserve?Status::NoSpace:Status::Ok;}
 Status recoverAck() {
  if (!fs.exists("/h2ack")) return Status::Ok;
  std::string marker;
  if (!fs.read("/h2ack", marker, 20) || marker.size() != 20 ||
      marker.compare(0, 4, "H2A2")) return Status::Corrupted;
  size_t position = 16;
  if (get(marker, position, 4) != crc(marker, 16)) return Status::Corrupted;
  position = 4;
  const auto index = get(marker, position, 4);
  const auto checkpointCrc = get(marker, position, 4);
  const auto outboxCrc = get(marker, position, 4);
  if (index >= kMaxOutboxEntries) return Status::Corrupted;
  const auto outboxPath = slot(index);

  OutboxItem action;
  {
   std::string record;
   std::string_view payload;
   if (!fs.read("/h2ack_o", record, limit) || crc(record, record.size()) != outboxCrc ||
       !decodeMetadata(record, action, payload)) return Status::Corrupted;
   if (fs.exists(outboxPath) && !fs.verify(outboxPath, record, limit)) return Status::Corrupted;
  }

  H2CheckpointFiles saves(fs);
  Checkpoint checkpoint;
  bool needsSave;
  {
   std::string record;
   if (!fs.read("/h2ack_c", record, 24800) || crc(record, record.size()) != checkpointCrc ||
       decodeH2Record(record, checkpoint) != Status::Ok ||
       checkpoint.ownerAccountId != action.ownerAccountId ||
       checkpoint.matchId != action.matchId) return Status::Corrupted;

   Checkpoint previous;
   const auto status = saves.load(action.ownerAccountId, action.matchId, previous);
   if (status != Status::Ok) return status;
   std::string previousRecord;
   if (!encodeH2Record(previous, previousRecord)) return Status::Corrupted;
   needsSave = previousRecord != record;
   if (needsSave && (previous.stateVersion != checkpoint.stateVersion ||
       previous.ackedCloudVersion > checkpoint.ackedCloudVersion)) return Status::BadVersion;
  }
  return finishAck(saves, checkpoint, outboxPath, needsSave);
 }

 Status finishAck(H2CheckpointFiles& saves, const Checkpoint& checkpoint,
                  const std::string& outboxPath, bool needsSave) {
  if (needsSave) {
   const auto status = saves.save(checkpoint.ownerAccountId, checkpoint);
   if (status != Status::Ok) return status;
  }
  return fs.remove(outboxPath) && fs.remove("/h2ack") ? Status::Ok : Status::IoFail;
 }

 Status commitAck(const std::string& actor, const AckInfo& ack) {
  for (size_t i = 0; i < kMaxOutboxEntries; ++i) {
   const auto path = slot(i);
   if (!fs.exists(path)) continue;
   std::string outboxRecord;
   OutboxItem action;
   std::string_view payload;
   if (!fs.read(path, outboxRecord, limit) || !decodeMetadata(outboxRecord, action, payload)) {
    return Status::Corrupted;
   }
   if (action.ownerAccountId != actor || action.actionId != ack.actionId) continue;
   if (action.matchId != ack.matchId) return Status::AccountMismatch;
   if (int64_t(action.expectedVersion) + 1 != ack.serverVersion) return Status::BadVersion;
   H2CheckpointFiles saves(fs);
   Checkpoint checkpoint;
   const auto loaded = saves.load(actor, action.matchId, checkpoint);
   if (loaded != Status::Ok) return loaded;
   if (checkpoint.stateVersion < ack.serverVersion) return Status::BadVersion;
   const bool needsSave = checkpoint.ackedCloudVersion < ack.serverVersion;
   if (needsSave) {
    checkpoint.ackedCloudVersion = ack.serverVersion;
    if (checkpoint.stateVersion == ack.serverVersion) {
     checkpoint.activeSeat = ack.activeSeat;
     checkpoint.syncState = 2;
    }
   }
   std::string checkpointRecord;
   if (!encodeH2Record(checkpoint, checkpointRecord)) return Status::BadArg;
   const auto status = admission(4ULL * checkpointRecord.size() + 2ULL * outboxRecord.size() + 16384);
   if (status != Status::Ok) return status;
   std::string marker = "H2A2";
   put(marker, i, 4);
   put(marker, crc(checkpointRecord, checkpointRecord.size()), 4);
   put(marker, crc(outboxRecord, outboxRecord.size()), 4);
   put(marker, crc(marker, marker.size()), 4);
   if (!writeJournalPayload("/h2ack_c", checkpointRecord, 24800) ||
       !writeJournalPayload("/h2ack_o", outboxRecord, limit) ||
       !durableReplace(fs, "/h2ack", marker, 20)) return Status::IoFail;
   return finishAck(saves, checkpoint, path, needsSave);
  }
  return Status::NotFound;
 }
public:
 bool hasOutboxRecords() {
  for (size_t index = 0; index < kMaxOutboxEntries; ++index)
   if (fs.exists(slot(index))) return true;
  return false;
 }
 Status discardInactiveStaging() {
  if (fs.exists("/h2txn") || fs.exists("/h2ack")) return Status::IoFail;
  for (const auto* path : {"/h2txn_c", "/h2txn_o", "/h2txn_c.stage",
                           "/h2txn_o.stage", "/h2txn.stage",
                           "/h2ack_c", "/h2ack_o", "/h2ack_c.stage",
                           "/h2ack_o.stage", "/h2ack.stage"}) {
   if (fs.exists(path) && (!fs.remove(path) || fs.exists(path))) return Status::IoFail;
  }
  for (size_t i = 0; i < kMaxOutboxEntries; ++i) {
   const auto path = slot(i) + ".stage";
   if (fs.exists(path) && (!fs.remove(path) || fs.exists(path))) return Status::IoFail;
  }
  return Status::Ok;
 }
 Status checkNewSlot(uint64_t bytes) {
  size_t count = 0;
  uint64_t total = 0;
  for (size_t index = 0; index < kMaxOutboxEntries; ++index) {
   const auto path = slot(index);
   if (!fs.exists(path)) continue;
   std::string record;
   OutboxItem action;
   std::string_view payload;
   if (!fs.read(path, record, limit) || !decodeMetadata(record, action, payload)) {
    return Status::Corrupted;
   }
   ++count;
   total += payload.size();
  }
  return count >= kMaxOutboxEntries || bytes > kMaxOutboxBytes || total > kMaxOutboxBytes - bytes
      ? Status::NoSpace : Status::Ok;
 }
 Status enqueue(const std::string& actor, const OutboxItem& action) {
  if (fs.exists("/h2txn") || fs.exists("/h2ack")) return Status::IoFail;
  if (actor != action.ownerAccountId) return Status::AccountMismatch;
  if (action.state != OutboxState::Pending || action.lastError) return Status::BadArg;
  std::string record;
  if (!encode(action, record)) return Status::BadArg;
  size_t target;
  const auto located = locate(action, record, action.payloadJson.size(), target);
  if (located != Status::Ok) return located;
  const auto path = slot(target);
  // Under the single-writer contract, an occupied result is an exact match.
  if (fs.exists(path)) return Status::Ok;
  const auto admitted = admission(record.size() + 4096);
  if (admitted != Status::Ok) return admitted;
  return durableReplace(fs, path, record, limit) ? Status::Ok : Status::IoFail;
 }
 Status checkCapacity(uint64_t bytes){return admission(bytes);}
 Status acknowledge(const std::string& actor, const AckInfo& ack) {
  if (fs.exists("/h2txn") || fs.exists("/h2ack")) return Status::IoFail;
  if (actor != ack.ownerAccountId) return Status::AccountMismatch;
  if (ack.accepted && ack.stale40001) return Status::BadArg;
  if (ack.stale40001) return markConflict(actor, ack.matchId, ack.actionId, 40001);
  if (!ack.accepted || ack.serverVersion <= 0) return Status::BadArg;
  return commitAck(actor, ack);
 }
 Status markConflict(const std::string& actor,const std::string& match,const std::string& action,int32_t error){if(fs.exists("/h2txn")||fs.exists("/h2ack"))return Status::IoFail;if(error<=0)return Status::BadArg;for(size_t i=0;i<kMaxOutboxEntries;i++){if(!fs.exists(slot(i)))continue;std::string raw;OutboxItem x;if(!fs.read(slot(i),raw,limit)||!decode(raw,x))return Status::Corrupted;if(x.ownerAccountId!=actor||x.actionId!=action)continue;if(x.matchId!=match)return Status::AccountMismatch;x.state=OutboxState::StaleConflict;x.lastError=error;if(!encode(x,raw))return Status::BadArg;auto st=admission(raw.size()+4096);if(st!=Status::Ok)return st;return durableReplace(fs,slot(i),raw,limit)?Status::Ok:Status::IoFail;}return Status::NotFound;}
 explicit H2TransactionFiles(H2DurableFiles& f):fs(f){}
 Status recover() {
  if (fs.exists("/h2ack")) {
   if (fs.exists("/h2txn")) return Status::Corrupted;
   return recoverAck();
  }
  if (!fs.exists("/h2txn")) return Status::Ok;

  std::string journal;
  if (!fs.read("/h2txn", journal, 32) || journal.size() != 16 ||
      journal.compare(0, 4, "H2T2")) return Status::Corrupted;
  size_t position = 12;
  if (get(journal, position, 4) != crc(journal, 12)) return Status::Corrupted;
  position = 4;
  const auto checkpointCrc = get(journal, position, 4);
  const auto outboxCrc = get(journal, position, 4);

  H2CheckpointFiles saves(fs);
  Checkpoint checkpoint;
  bool alreadySaved = false;
  {
   std::string checkpointRecord;
   if (!fs.read("/h2txn_c", checkpointRecord, 24800) ||
       crc(checkpointRecord, checkpointRecord.size()) != checkpointCrc ||
       decodeH2Record(checkpointRecord, checkpoint) != Status::Ok) return Status::Corrupted;

   Checkpoint current;
   bool fromBackup = false;
   const auto status = saves.load(checkpoint.ownerAccountId, checkpoint.matchId, current, &fromBackup);
   if (status != Status::NotFound && status != Status::Ok) return status;
   if (status == Status::Ok) {
    if (checkpoint.stateVersion < current.stateVersion ||
        checkpoint.ackedCloudVersion < current.ackedCloudVersion) return Status::BadVersion;
    std::string currentRecord;
    alreadySaved = !fromBackup && encodeH2Record(current, currentRecord) &&
                   currentRecord == checkpointRecord;
   }
  }

  {
   std::string outboxRecord;
   OutboxItem action;
   std::string_view payload;
   if (!fs.read("/h2txn_o", outboxRecord, limit) ||
       crc(outboxRecord, outboxRecord.size()) != outboxCrc || !decodeMetadata(outboxRecord, action, payload) ||
       checkpoint.ownerAccountId != action.ownerAccountId ||
       checkpoint.matchId != action.matchId) return Status::Corrupted;
   size_t target;
   const auto status = locate(action, outboxRecord, payload.size(), target);
   if (status != Status::Ok) return status;
   const auto path = slot(target);
   // Recovery may resume after this exact record was published.
   if (!fs.exists(path) && !durableReplace(fs, path, outboxRecord, limit)) return Status::IoFail;
  }

  if (!alreadySaved) {
   const auto status = saves.save(checkpoint.ownerAccountId, checkpoint);
   if (status != Status::Ok) return status;
  }
  return fs.remove("/h2txn") ? Status::Ok : Status::IoFail;
 }
 Status commit(const std::string& actor, const Checkpoint& checkpoint, const OutboxItem& action) {
  if (action.state != OutboxState::Pending || action.lastError != 0) return Status::BadArg;
  if (actor != checkpoint.ownerAccountId || actor != action.ownerAccountId ||
      checkpoint.matchId != action.matchId) return Status::AccountMismatch;
  if (fs.exists("/h2txn") || fs.exists("/h2ack")) return Status::IoFail;

  H2CheckpointFiles saves(fs);
  bool advancesCheckpoint = false;
  auto status = saves.checkVersion(actor, checkpoint, &advancesCheckpoint);
  if (status != Status::Ok) return status;
  {
   std::string checkpointRecord, outboxRecord;
   if (!encodeH2Record(checkpoint, checkpointRecord) || !encode(action, outboxRecord)) {
    return Status::BadArg;
   }
   size_t target;
   status = locate(action, outboxRecord, action.payloadJson.size(), target);
   if (status != Status::Ok) return status;
   status = admission(4ULL * checkpointRecord.size() + 2ULL * outboxRecord.size() + 16384);
   if (status != Status::Ok) return status;

   std::string marker = "H2T2";
   put(marker, crc(checkpointRecord, checkpointRecord.size()), 4);
   put(marker, crc(outboxRecord, outboxRecord.size()), 4);
   put(marker, crc(marker, marker.size()), 4);
   if (!writeJournalPayload("/h2txn_c", checkpointRecord, 24800) ||
       !writeJournalPayload("/h2txn_o", outboxRecord, limit) ||
       !durableReplace(fs, "/h2txn", marker, 32)) return Status::IoFail;
   // New versions were checked before publication, so the
   // single writer can publish the records and slot it just verified. If this
   // is interrupted, the published marker still drives the normal recovery.
   if (advancesCheckpoint) {
    const auto outboxPath = slot(target);
    if (!fs.exists(outboxPath) && !durableReplace(fs, outboxPath, outboxRecord, limit))
     return Status::IoFail;
    const auto saved = saves.save(actor, checkpoint);
    if (saved != Status::Ok) return saved;
    return fs.remove("/h2txn") ? Status::Ok : Status::IoFail;
   }
  }
  return recover();
 }
 Status read(const std::string& actor, size_t index, OutboxItem& out) {
  if (fs.exists("/h2txn") || fs.exists("/h2ack")) return Status::IoFail;
  return readSlot(actor, index, out);
 }
 Status firstPendingForMatch(const std::string& actor, const std::string& match, OutboxItem& out) {
  if (fs.exists("/h2txn") || fs.exists("/h2ack")) return Status::IoFail;
  OutboxItem first;
  bool duplicateVersion = false;
  for (size_t index = 0; index < kMaxOutboxEntries; ++index) {
   OutboxItem action;
   const auto status = readSlot(actor, index, action);
   if (status == Status::NotFound || status == Status::AccountMismatch) continue;
   if (status != Status::Ok) return status;
   if (action.matchId != match) continue;
   if (action.state != OutboxState::Pending) return Status::BadVersion;
   if (first.actionId.empty() || action.expectedVersion < first.expectedVersion) {
    first = std::move(action);
    duplicateVersion = false;
   } else if (action.expectedVersion == first.expectedVersion) {
    duplicateVersion = true;
   }
  }
  if (first.actionId.empty()) return Status::NotFound;
  if (duplicateVersion) return Status::BadVersion;
  out = std::move(first);
  return Status::Ok;
 }

private:
 Status readSlot(const std::string& actor, size_t index, OutboxItem& out) {
  if (index >= kMaxOutboxEntries) return Status::BadArg;
  const auto path = slot(index);
  if (!fs.exists(path)) return Status::NotFound;
  std::string record;
  OutboxItem action;
  std::string_view payload;
  if (!fs.read(path, record, limit) || !decodeMetadata(record, action, payload)) return Status::Corrupted;
  if (action.ownerAccountId != actor) return Status::AccountMismatch;
  action.payloadJson.assign(payload);
  out = std::move(action);
  return Status::Ok;
 }
};
}
