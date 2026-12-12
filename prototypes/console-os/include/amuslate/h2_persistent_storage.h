#pragma once
#include "h2_storage.h"
#include "h2_transaction_files.h"
#include "h2_sd_files.h"
#include <optional>
namespace amuslate {
// Single writer; no volatile persistence fallback. Unsupported operations fail closed.
class H2PersistentStorage final : public IH2Storage {
 H2DurableFiles& fs; H2CheckpointFiles saves; mutable H2TransactionFiles tx;
 IH2AccountCredentialsCleanup* credentialCleanup;
 H2SdFiles* sdFiles;
 bool mounted=false, frozen=false;
 struct PreparedSlot { std::string account; std::string match; };
 std::optional<PreparedSlot> preparedSlot;
 static bool cloudId(const std::string& s,size_t max){if(s.empty()||s.size()>max||s=="."||s=="..")return false;for(char c:s)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'))return false;return true;}
 static std::string cloudPath(const std::string& a,const std::string& g,const std::string& i){return "/h2s_"+std::to_string(a.size())+"_"+a+"_"+std::to_string(g.size())+"_"+g+"_"+i;}
 static void putCloud(std::string& s,uint64_t v,size_t n){while(n){--n;s.push_back(static_cast<char>((v>>(8*n))&255));}}
 static uint64_t getCloud(const std::string& s,size_t& p,size_t n){uint64_t v=0;while(n--)v=(v<<8)|static_cast<unsigned char>(s[p++]);return v;}
 static uint32_t cloudCrc(const std::string& s,size_t n){uint32_t c=~0u;for(size_t i=0;i<n;i++){c^=static_cast<unsigned char>(s[i]);for(int j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}return ~c;}
 static constexpr size_t cloudLimit=256;
 static bool cloudIds(const std::string& a,const std::string& g,const std::string& i){return cloudId(a,kMaxAcctLen)&&cloudId(g,kMaxSlugLen)&&cloudId(i,kMaxMatchLen);}

 bool canReleaseCheckpointSlot(const std::string& path, std::optional<bool>& hasOutbox) {
   Checkpoint record;
   if (!saves.readAcknowledgedCompletion(path, record)) return false;
   if (!hasOutbox.has_value()) hasOutbox = tx.hasOutboxRecords();
   if (!*hasOutbox) return true;
   for (size_t index = 0; index < kMaxOutboxEntries; ++index) {
    OutboxItem item;
    const auto status = tx.read(record.ownerAccountId, index, item);
    if (status == Status::Ok) {
     if (item.matchId == record.matchId) return false;
    } else if (status != Status::NotFound && status != Status::AccountMismatch) {
     return false;
    }
   }
   return true;
 }
 Status admitCheckpoint(const std::string& account, const std::string& match,
                        bool completedSave = false, bool onlyExisting = false) {
  std::optional<bool> hasOutbox;
  return saves.admitSlot(account, match,
    [this, &hasOutbox](const std::string& path) { return canReleaseCheckpointSlot(path, hasOutbox); },
    completedSave, onlyExisting);
 }

 Status recoverCleanup(){
  if (!fs.exists("/h2cleanup")) {
   constexpr const char* unpublished = "/h2cleanup.stage";
   if (fs.exists(unpublished) && (!fs.remove(unpublished) || fs.exists(unpublished))) {
    return Status::IoFail;
   }
   return tx.discardInactiveStaging();
  }
  std::string raw;if(!fs.read("/h2cleanup",raw,80))return Status::IoFail;
  if(raw.size()<9)return Status::Corrupted;
  const bool requiresCredentials=raw.compare(0,4,"H2L2")==0;
  if(!requiresCredentials&&raw.compare(0,4,"H2L1"))return Status::Corrupted;
  size_t p=raw.size()-4;if(getCloud(raw,p,4)!=cloudCrc(raw,raw.size()-4))return Status::BadCrc;
  auto a=raw.substr(4,raw.size()-8);if(!cloudId(a,kMaxAcctLen))return Status::Corrupted;
  // Never discard an unsent or conflicted action.
  for(size_t i=0;i<kMaxOutboxEntries;i++){OutboxItem x;auto st=tx.read(a,i,x);if(st==Status::Ok)return Status::AuthRequired;if(st!=Status::NotFound&&st!=Status::AccountMismatch)return st;}
  const auto stagingStatus=tx.discardInactiveStaging();
  if(stagingStatus!=Status::Ok)return stagingStatus;
  if(requiresCredentials){
   if(!credentialCleanup)return Status::IoFail;
   const auto status=credentialCleanup->eraseAccountCredentials(a);
   if(status!=Status::Ok)return status;
  }
  for(const auto* kind:{"/h2c_","/h2s_","/h2pin_"}){const auto prefix=std::string(kind)+std::to_string(a.size())+"_"+a+"_";for(;;){std::string path;if(!fs.firstWithPrefix(prefix,path))return Status::IoFail;if(path.empty())break;if(path.compare(0,prefix.size(),prefix)!=0||!fs.remove(path)||fs.exists(path))return Status::IoFail;}}
  return fs.remove("/h2cleanup")?Status::Ok:Status::IoFail;
 }
 Status gate(bool write=false) const {if(!mounted)return Status::NotMounted;if(journalState()!=JournalState::None)return Status::IoFail;if(write&&frozen)return Status::OtaFreeze;return Status::Ok;}
public:
 explicit H2PersistentStorage(H2DurableFiles& f, IH2AccountCredentialsCleanup* cleanup=nullptr,
                              H2SdFiles* sd=nullptr)
     :fs(f),saves(f),tx(f),credentialCleanup(cleanup),sdFiles(sd){}
 Status mount() override {preparedSlot.reset();mounted=false;if(!fs.mount())return Status::IoFail;auto s=tx.recover();if(s==Status::Ok)s=recoverCleanup();mounted=s==Status::Ok;return s;}
 bool isMounted() const override{return gate()==Status::Ok;}
 void setOtaFreeze(bool f) override{preparedSlot.reset();frozen=f;}
 bool isOtaFrozen() const override{return frozen;}
 JournalState journalState() const override{return fs.exists("/h2txn")||fs.exists("/h2ack")||fs.exists("/h2cleanup")?JournalState::Committed:JournalState::None;}
 AdmissionInfo checkAdmission(const std::string& a,uint64_t c,uint64_t o,bool backup,bool slot) const override {AdmissionInfo r; r.code=gate(true);if(r.code!=Status::Ok)return r;if(a.empty()||a.size()>kMaxAcctLen){r.code=Status::BadArg;return r;}if(c>24800||o>kMaxOutboxBytes){r.code=Status::TooLarge;return r;}r.neededBytes=c*(backup?4:2)+o*2+16384;uint64_t t=0,u=0;constexpr uint64_t reserve=kLittleFsReserveBytes+65536ULL;if(!fs.capacity(t,u)||u>t){r.code=Status::IoFail;return r;}r.usableBytes=t-u>reserve?t-u-reserve:0;if(slot){r.code=tx.checkNewSlot(o);if(r.code!=Status::Ok)return r;}r.ok=r.neededBytes<=r.usableBytes;r.code=r.ok?Status::Ok:Status::NoSpace;return r;}
 // Preflight one match before the board accepts a move. This is a read-only
 // slot check, and commit still checks the byte budget and journals the move.
 Status prepareMoveSlot(const std::string& account, const std::string& match) {
  preparedSlot.reset();
  const auto writable = gate(true);
  if (writable != Status::Ok) return writable;
  const auto status = admitCheckpoint(account, match);
  if (status == Status::Ok) preparedSlot = PreparedSlot{account, match};
  return status;
 }
 Status saveCheckpoint(const std::string& account, const Checkpoint& checkpoint) override {
  preparedSlot.reset();
  auto status = gate(true);
  if (status != Status::Ok) return status;
  if (account != checkpoint.ownerAccountId) return Status::AccountMismatch;
  status = admitCheckpoint(account, checkpoint.matchId, H2CheckpointFiles::acknowledgedCompletion(checkpoint));
  if (status != Status::Ok) return status;
  status = saves.checkVersion(account, checkpoint);
  if (status != Status::Ok) return status;
  const auto admission = checkAdmission(account, 24800, 0, true, false);
  return admission.ok ? saves.save(account, checkpoint) : admission.code;
 }
 Status loadCheckpoint(const std::string& a,const std::string& m,Checkpoint& c,bool* b=nullptr) override {auto s=gate();return s==Status::Ok?saves.load(a,m,c,b):s;}
 Status commitAtomic(const std::string& account, const Checkpoint& checkpoint, const OutboxItem* item) override {
  if (!item) return saveCheckpoint(account, checkpoint);
  auto status = gate(true);
  if (status != Status::Ok) return status;
  if (account != checkpoint.ownerAccountId) return Status::AccountMismatch;
  const bool preflight = preparedSlot && preparedSlot->account == account &&
      preparedSlot->match == checkpoint.matchId;
  preparedSlot.reset();
  if (!preflight) status = admitCheckpoint(account, checkpoint.matchId);
  return status == Status::Ok ? tx.commit(account, checkpoint, *item) : status;
 }
 Status recoverJournal(const std::string&) override {if(frozen)return Status::OtaFreeze;return mount();}
 Status listOutbox(const std::string& a,std::vector<OutboxItem>& out) const override {out.clear();auto s=gate();if(s!=Status::Ok)return s;for(size_t i=0;i<kMaxOutboxEntries;i++){OutboxItem x;s=tx.read(a,i,x);if(s==Status::Ok)out.push_back(std::move(x));else if(s!=Status::NotFound&&s!=Status::AccountMismatch){out.clear();return s;}}return Status::Ok;}
 Status nextPendingMove(const std::string& account, const std::string& match, OutboxItem& out) const override {
  const auto access = gate();
  if (access != Status::Ok) return access;
  if (!cloudId(account,kMaxAcctLen)||!isH2CanonicalUuid(match)) return Status::BadArg;
  OutboxItem action;
  const auto status = tx.firstPendingForMatch(account, match, action);
  if (status != Status::Ok) return status;
  // Only the move RPC has the reviewed canonical replay contract.
  if (action.actionType != 1 || !isH2CanonicalUuid(action.actionId)) return Status::BadArg;
  out = std::move(action);
  return Status::Ok;
 }
 Status applyAck(const std::string& a,const AckInfo& ack,Checkpoint* c) override {preparedSlot.reset();auto s=gate(true);if(s!=Status::Ok)return s;s=tx.acknowledge(a,ack);if(s==Status::Ok&&c)return saves.load(a,ack.matchId,*c);return s;}
 Status markOutboxState(const std::string& a,const std::string& action,OutboxState state,int32_t error) override {preparedSlot.reset();auto s=gate(true);if(s!=Status::Ok)return s;if(state!=OutboxState::StaleConflict)return Status::BadArg;for(size_t i=0;i<kMaxOutboxEntries;i++){OutboxItem x;s=tx.read(a,i,x);if(s==Status::Ok&&x.actionId==action)return tx.markConflict(a,x.matchId,action,error);if(s!=Status::Ok&&s!=Status::NotFound&&s!=Status::AccountMismatch)return s;}return Status::NotFound;}
 Status enqueueOutbox(const std::string& a,const OutboxItem& x) override {
  preparedSlot.reset();
  auto status = gate(true);
  if (status != Status::Ok) return status;
  if (a != x.ownerAccountId) return Status::AccountMismatch;
  status = admitCheckpoint(a, x.matchId, false, true);
  return status == Status::Ok ? tx.enqueue(a,x) : status;
 }
 Status rebuildOutbox(const std::string& a) override {
  auto status = gate();
  if (status != Status::Ok) return status;
  for (size_t i = 0; i < kMaxOutboxEntries; ++i) {
   OutboxItem item;
   status = tx.read(a, i, item);
   if (status != Status::Ok && status != Status::NotFound &&
       status != Status::AccountMismatch) return status;
  }
  return Status::Ok;
 }
 Status migrateLegacy(const std::string&,const std::string&,const std::string&,bool,const std::string&,Checkpoint&) override{return Status::BadVersion;}
 Status saveCloudRecord(const std::string& a,const CloudSyncRecord& r) override {
  auto st=gate(true);if(st!=Status::Ok)return st;if(a!=r.ownerAccountId)return Status::AccountMismatch;if(!cloudIds(a,r.gameId,r.saveId))return Status::BadArg;if(r.schemaVer!=1)return Status::BadVersion;
  auto admission=checkAdmission(a,0,0,false,false);if(!admission.ok)return admission.code;
  std::string s="H2S1";putCloud(s,a.size(),1);putCloud(s,r.gameId.size(),1);putCloud(s,r.saveId.size(),1);putCloud(s,r.schemaVer,4);putCloud(s,r.localRev,8);putCloud(s,r.cloudRev,8);putCloud(s,(r.conflict?1:0)|(r.hasPrivate?2:0),1);s+=a+r.gameId+r.saveId;putCloud(s,cloudCrc(s,s.size()),4);
  return durableReplace(fs,cloudPath(a,r.gameId,r.saveId),s,cloudLimit)?Status::Ok:Status::IoFail;
 }
 Status loadCloudRecord(const std::string& a,const std::string& g,const std::string& i,CloudSyncRecord& out) const override {
  auto st=gate();if(st!=Status::Ok)return st;if(!cloudIds(a,g,i))return Status::BadArg;auto path=cloudPath(a,g,i);if(!fs.exists(path))return Status::NotFound;std::string s;if(!fs.read(path,s,cloudLimit))return Status::IoFail;if(s.size()<32||s.compare(0,4,"H2S1"))return Status::Corrupted;
  size_t p=s.size()-4;if(getCloud(s,p,4)!=cloudCrc(s,s.size()-4))return Status::BadCrc;p=4;auto al=getCloud(s,p,1),gl=getCloud(s,p,1),il=getCloud(s,p,1);CloudSyncRecord r;r.schemaVer=getCloud(s,p,4);r.localRev=getCloud(s,p,8);r.cloudRev=getCloud(s,p,8);auto flags=getCloud(s,p,1);if(r.schemaVer!=1)return Status::BadVersion;if(flags>3||p+al+gl+il+4!=s.size())return Status::Corrupted;r.ownerAccountId=s.substr(p,al);p+=al;r.gameId=s.substr(p,gl);p+=gl;r.saveId=s.substr(p,il);if(r.ownerAccountId!=a||r.gameId!=g||r.saveId!=i)return Status::AccountMismatch;r.conflict=flags&1;r.hasPrivate=flags&2;out=std::move(r);return Status::Ok;
 }
 Status writeSdSlice(const std::string& account, bool mediaPresent, const std::string& name,
                     const uint8_t* data, size_t length, uint64_t offset) override {
  const auto status=gate(true);
  if(status!=Status::Ok)return status;
  return sdFiles&&mediaPresent?sdFiles->writeExport(account,name,offset,data,length):Status::NoMedia;
 }
 Status finishSdExport(const std::string& account, const std::string& name,
                       uint32_t size, uint32_t crc) override {
  const auto status=gate(true);
  if(status!=Status::Ok)return status;
  return sdFiles?sdFiles->finishExport(account,name,size,crc):Status::NoMedia;
 }
 Status runLifecycleOp(const std::string& a,const std::string& b,CleanupOp op,bool fail=false) override {preparedSlot.reset();auto s=gate(true);if(s!=Status::Ok)return s;if(a!=b)return Status::AccountMismatch;if(!cloudId(a,kMaxAcctLen))return Status::BadArg;if(fail)return Status::IoFail;if(op==CleanupOp::LogoutKeepSaves)return Status::Ok;if(op!=CleanupOp::RemoveAccountFromConsole)return Status::AuthRequired;
  for(size_t i=0;i<kMaxOutboxEntries;i++){OutboxItem x;s=tx.read(a,i,x);if(s==Status::Ok)return Status::AuthRequired;if(s!=Status::NotFound&&s!=Status::AccountMismatch)return s;}
  auto admission=checkAdmission(a,0,0,false,false);if(!admission.ok)return admission.code;std::string raw=(credentialCleanup?"H2L2":"H2L1")+a;putCloud(raw,cloudCrc(raw,raw.size()),4);if(!durableReplace(fs,"/h2cleanup",raw,80))return Status::IoFail;return recoverCleanup();}
};
}
