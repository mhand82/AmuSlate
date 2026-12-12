#pragma once
#include "h2_durable_files.h"
#include "h2_record.h"
namespace amuslate {
// Single writer. Flat names use length prefixes to avoid account/match collisions.
class H2CheckpointFiles {
 H2DurableFiles& fs;
 static bool id(const std::string& s,size_t max){if(s.empty()||s.size()>max||s=="."||s==".."||(s.size()>=4&&s.substr(s.size()-4)==".bak")||(s.size()>=6&&s.substr(s.size()-6)==".stage"))return false;for(char c:s)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'))return false;return true;}
 static std::string path(const std::string& a,const std::string& m){return "/h2c_"+std::to_string(a.size())+"_"+a+"_"+m;}
 static constexpr size_t limit=24800;
 Status read(const std::string& p,const std::string& a,const std::string& m,Checkpoint& out,bool includePayload){if(!fs.exists(p))return Status::NotFound;std::string raw;if(!fs.read(p,raw,limit))return Status::IoFail;Checkpoint c;auto st=includePayload?decodeH2Record(raw,c):decodeH2RecordMetadata(raw,c);if(st!=Status::Ok)return st;if(c.ownerAccountId!=a||c.matchId!=m)return Status::AccountMismatch;out=std::move(c);return Status::Ok;}
 Status loadRecord(const std::string& account, const std::string& match, Checkpoint& out,
                   bool* backup, bool includePayload) {
  if (backup) *backup = false;
  if (!id(account, kMaxAcctLen) || !id(match, kMaxMatchLen)) return Status::BadArg;
  const auto primary = path(account, match);
  const auto status = read(primary, account, match, out, includePayload);
  if (status == Status::Ok || status == Status::AccountMismatch || status == Status::IoFail) {
   return status;
  }
  const auto backupStatus = read(primary + ".bak", account, match, out, includePayload);
  if (backupStatus == Status::Ok && backup) *backup = true;
  return backupStatus == Status::NotFound ? status : backupStatus;
 }
public:
 explicit H2CheckpointFiles(H2DurableFiles& f):fs(f){}
 Status checkVersion(const std::string& account, const Checkpoint& candidate, bool* advancesCheckpoint = nullptr) {
  if (advancesCheckpoint) *advancesCheckpoint = false;
  Checkpoint current;
  const auto status = loadRecord(account, candidate.matchId, current, nullptr, false);
  if (status == Status::NotFound) {
   if (advancesCheckpoint) *advancesCheckpoint = true;
   return Status::Ok;
  }
  if (status != Status::Ok) return status;
  if (candidate.stateVersion < current.stateVersion ||
      candidate.ackedCloudVersion < current.ackedCloudVersion) {
   return Status::BadVersion;
  }
  if (advancesCheckpoint) *advancesCheckpoint = candidate.stateVersion > current.stateVersion;
  return Status::Ok;
 }
 static bool acknowledgedCompletion(const Checkpoint& checkpoint) {
  return checkpoint.ownerAccountId != "guest" &&
         checkpoint.topology == static_cast<uint8_t>(GameplayTopology::TurnBasedAsync) &&
         checkpoint.lifecycle == static_cast<uint8_t>(MatchLifecycle::Completed) &&
         checkpoint.turnState == static_cast<uint8_t>(TurnState::Resolved) &&
         checkpoint.stateVersion > 0 && checkpoint.stateVersion == checkpoint.ackedCloudVersion;
 }
 bool readAcknowledgedCompletion(const std::string& primary, Checkpoint& record) {
  std::string raw;
  return fs.read(primary, raw, limit) && decodeH2RecordMetadata(raw, record) == Status::Ok &&
         primary == path(record.ownerAccountId, record.matchId) && acknowledgedCompletion(record);
 }
 Status admitSlot(const std::string& account, const std::string& match,
                  const H2DurableFiles::CheckpointExclusion& exclude = {},
                  bool completedSave = false, bool onlyExisting = false) {
  if (!id(account, kMaxAcctLen) || !id(match, kMaxMatchLen)) return Status::BadArg;
  const auto primary = path(account, match);
  if (fs.exists(primary)) {
   if (!exclude || !exclude(primary) || completedSave) return Status::Ok;
  } else if (onlyExisting || fs.exists(primary + ".bak")) {
   return Status::Ok;
  }
  size_t count = 0;
  if (!fs.checkpointSlots(count, exclude)) return Status::IoFail;
  return count < kMaxConcurrentMatches ? Status::Ok : Status::NoSpace;
 }
 Status save(const std::string& a,const Checkpoint& c){if(!id(a,kMaxAcctLen)||!id(c.matchId,kMaxMatchLen))return Status::BadArg;if(a!=c.ownerAccountId)return Status::AccountMismatch;std::string raw;if(!encodeH2Record(c,raw))return Status::BadArg;auto p=path(a,c.matchId);if(fs.exists(p)){std::string old;if(!fs.read(p,old,limit))return Status::IoFail;Checkpoint prev;auto st=decodeH2RecordMetadata(old,prev);if(st==Status::Ok){if(prev.ownerAccountId!=a||prev.matchId!=c.matchId)return Status::AccountMismatch;if(!durableReplace(fs,p+".bak",old,limit))return Status::IoFail;}}return durableReplace(fs,p,raw,limit)?Status::Ok:Status::IoFail;}
 Status load(const std::string& account, const std::string& match, Checkpoint& out,
             bool* backup = nullptr) {
  return loadRecord(account, match, out, backup, true);
 }
};
}
