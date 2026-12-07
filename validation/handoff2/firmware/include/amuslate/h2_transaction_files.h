#pragma once
#include "h2_checkpoint_files.h"
#include <array>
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
 static bool encode(const OutboxItem& x,std::string& s){if(!id(x.ownerAccountId,kMaxAcctLen)||!id(x.matchId,kMaxMatchLen)||!id(x.actionId,kMaxActionLen)||x.payloadJson.size()>kMaxOutboxBytes||x.expectedVersion<0||(x.state!=OutboxState::Pending&&x.state!=OutboxState::StaleConflict))return false;s="H2O2";put(s,x.ownerAccountId.size(),1);put(s,x.matchId.size(),1);put(s,x.actionId.size(),1);put(s,x.actionType,1);put(s,x.expectedVersion,4);put(s,x.createdEpochSec,8);put(s,x.payloadJson.size(),4);put(s,static_cast<uint8_t>(x.state),1);put(s,static_cast<uint32_t>(x.lastError),4);s+=x.ownerAccountId+x.matchId+x.actionId+x.payloadJson;put(s,crc(s,s.size()),4);return true;}
 static bool decode(const std::string& s,OutboxItem& x,bool copyPayload=true){if(s.size()<28||s.size()>limit||(s.compare(0,4,"H2O1")&&s.compare(0,4,"H2O2")))return false;size_t p=s.size()-4;if(get(s,p,4)!=crc(s,s.size()-4))return false;p=4;auto a=get(s,p,1),m=get(s,p,1),i=get(s,p,1);x.actionType=get(s,p,1);auto v=get(s,p,4);if(v>0x7fffffff)return false;x.expectedVersion=v;x.createdEpochSec=get(s,p,8);auto z=get(s,p,4);x.state=OutboxState::Pending;x.lastError=0;if(s.compare(0,4,"H2O2")==0){if(s.size()<33)return false;auto state=get(s,p,1);if(state>1)return false;x.state=static_cast<OutboxState>(state);x.lastError=static_cast<int32_t>(get(s,p,4));}if(p+a+m+i+z+4!=s.size()||z>kMaxOutboxBytes)return false;x.ownerAccountId=s.substr(p,a);p+=a;x.matchId=s.substr(p,m);p+=m;x.actionId=s.substr(p,i);p+=i;if(copyPayload)x.payloadJson=s.substr(p,z);return id(x.ownerAccountId,kMaxAcctLen)&&id(x.matchId,kMaxMatchLen)&&id(x.actionId,kMaxActionLen);}
 Status locate(const OutboxItem& x,const std::string& raw,size_t& target){target=kMaxOutboxEntries;size_t total=0;for(size_t i=0;i<kMaxOutboxEntries;i++){if(!fs.exists(slot(i))){if(target==kMaxOutboxEntries)target=i;continue;}std::string r;OutboxItem old;if(!fs.read(slot(i),r,limit)||!decode(r,old))return Status::Corrupted;if(old.ownerAccountId==x.ownerAccountId&&old.actionId==x.actionId){if(r!=raw)return Status::BadArg;target=i;return Status::Ok;}total+=old.payloadJson.size();}return target==kMaxOutboxEntries||total+x.payloadJson.size()>kMaxOutboxBytes?Status::NoSpace:Status::Ok;}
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
   if (!fs.read("/h2ack_o", record, limit) || crc(record, record.size()) != outboxCrc ||
       !decode(record, action, false)) return Status::Corrupted;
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
  if (needsSave) {
   const auto status = saves.save(action.ownerAccountId, checkpoint);
   if (status != Status::Ok) return status;
  }
  return fs.remove(outboxPath) && fs.remove("/h2ack") ? Status::Ok : Status::IoFail;
 }

 Status publishAck(const std::string& actor, const AckInfo& ack) {
  for (size_t i = 0; i < kMaxOutboxEntries; ++i) {
   const auto path = slot(i);
   if (!fs.exists(path)) continue;
   std::string outboxRecord;
   OutboxItem action;
   if (!fs.read(path, outboxRecord, limit) || !decode(outboxRecord, action, false)) {
    return Status::Corrupted;
   }
   if (action.ownerAccountId != actor || action.actionId != ack.actionId) continue;
   if (action.matchId != ack.matchId) return Status::AccountMismatch;
   if (int64_t(action.expectedVersion) + 1 != ack.serverVersion) return Status::BadVersion;
   std::string checkpointRecord;
   {
    H2CheckpointFiles saves(fs);
    Checkpoint checkpoint;
    const auto status = saves.load(actor, action.matchId, checkpoint);
    if (status != Status::Ok) return status;
    if (checkpoint.stateVersion < ack.serverVersion) return Status::BadVersion;
    if (checkpoint.ackedCloudVersion < ack.serverVersion) {
     checkpoint.ackedCloudVersion = ack.serverVersion;
     if (checkpoint.stateVersion == ack.serverVersion) {
      checkpoint.activeSeat = ack.activeSeat;
      checkpoint.syncState = 2;
     }
    }
    if (!encodeH2Record(checkpoint, checkpointRecord)) return Status::BadArg;
   }
   const auto status = admission(4ULL * checkpointRecord.size() + 2ULL * outboxRecord.size() + 16384);
   if (status != Status::Ok) return status;
   std::string marker = "H2A2";
   put(marker, i, 4);
   put(marker, crc(checkpointRecord, checkpointRecord.size()), 4);
   put(marker, crc(outboxRecord, outboxRecord.size()), 4);
   put(marker, crc(marker, marker.size()), 4);
   if (!durableReplace(fs, "/h2ack_c", checkpointRecord, 24800) ||
       !durableReplace(fs, "/h2ack_o", outboxRecord, limit) ||
       !durableReplace(fs, "/h2ack", marker, 20)) return Status::IoFail;
   return Status::Ok;
  }
  return Status::NotFound;
 }
public:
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
 Status checkNewSlot(uint64_t bytes){size_t count=0;uint64_t total=0;for(size_t i=0;i<kMaxOutboxEntries;i++){if(!fs.exists(slot(i)))continue;std::string raw;OutboxItem x;if(!fs.read(slot(i),raw,limit)||!decode(raw,x))return Status::Corrupted;++count;total+=x.payloadJson.size();}return count>=kMaxOutboxEntries||bytes>kMaxOutboxBytes||total>kMaxOutboxBytes-bytes?Status::NoSpace:Status::Ok;}
 Status enqueue(const std::string& actor,const OutboxItem& x){if(fs.exists("/h2txn")||fs.exists("/h2ack"))return Status::IoFail;if(actor!=x.ownerAccountId)return Status::AccountMismatch;if(x.state!=OutboxState::Pending||x.lastError)return Status::BadArg;std::string raw;if(!encode(x,raw))return Status::BadArg;size_t i;auto s=locate(x,raw,i);if(s!=Status::Ok)return s;s=admission(raw.size()+4096);if(s!=Status::Ok)return s;return durableReplace(fs,slot(i),raw,limit)?Status::Ok:Status::IoFail;}
 Status checkCapacity(uint64_t bytes){return admission(bytes);}
 Status acknowledge(const std::string& actor, const AckInfo& ack) {
  if (fs.exists("/h2txn") || fs.exists("/h2ack")) return Status::IoFail;
  if (actor != ack.ownerAccountId) return Status::AccountMismatch;
  if (ack.accepted && ack.stale40001) return Status::BadArg;
  if (ack.stale40001) return markConflict(actor, ack.matchId, ack.actionId, 40001);
  if (!ack.accepted || ack.serverVersion <= 0) return Status::BadArg;
  const auto status = publishAck(actor, ack);
  return status == Status::Ok ? recoverAck() : status;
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
   if (!fs.read("/h2txn_o", outboxRecord, limit) ||
       crc(outboxRecord, outboxRecord.size()) != outboxCrc || !decode(outboxRecord, action) ||
       checkpoint.ownerAccountId != action.ownerAccountId ||
       checkpoint.matchId != action.matchId) return Status::Corrupted;
   size_t target;
   const auto status = locate(action, outboxRecord, target);
   if (status != Status::Ok) return status;
   if (!durableReplace(fs, slot(target), outboxRecord, limit)) return Status::IoFail;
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
  auto status = saves.checkVersion(actor, checkpoint);
  if (status != Status::Ok) return status;
  {
   std::string checkpointRecord, outboxRecord;
   if (!encodeH2Record(checkpoint, checkpointRecord) || !encode(action, outboxRecord)) {
    return Status::BadArg;
   }
   size_t target;
   status = locate(action, outboxRecord, target);
   if (status != Status::Ok) return status;
   status = admission(4ULL * checkpointRecord.size() + 2ULL * outboxRecord.size() + 16384);
   if (status != Status::Ok) return status;

   std::string marker = "H2T2";
   put(marker, crc(checkpointRecord, checkpointRecord.size()), 4);
   put(marker, crc(outboxRecord, outboxRecord.size()), 4);
   put(marker, crc(marker, marker.size()), 4);
   if (!durableReplace(fs, "/h2txn_c", checkpointRecord, 24800) ||
       !durableReplace(fs, "/h2txn_o", outboxRecord, limit) ||
       !durableReplace(fs, "/h2txn", marker, 32)) return Status::IoFail;
  }
  return recover();
 }
 Status read(const std::string& actor,size_t i,OutboxItem& x){if(fs.exists("/h2txn")||fs.exists("/h2ack"))return Status::IoFail;if(i>=kMaxOutboxEntries)return Status::BadArg;if(!fs.exists(slot(i)))return Status::NotFound;std::string r;OutboxItem tmp;if(!fs.read(slot(i),r,limit)||!decode(r,tmp))return Status::Corrupted;if(tmp.ownerAccountId!=actor)return Status::AccountMismatch;x=std::move(tmp);return Status::Ok;}
};
}
