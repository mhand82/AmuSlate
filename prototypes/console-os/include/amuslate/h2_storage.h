#pragma once
#include <string>
#include <vector>
#include "amuslate/h2_types.h"
namespace amuslate {
class IH2AccountCredentialsCleanup {
public:
 virtual ~IH2AccountCredentialsCleanup() = default;
 // Called only after the account cleanup journal is durable.
 // Erasing a previously removed account must succeed.
 virtual Status eraseAccountCredentials(const std::string& account) = 0;
};
class IH2Storage {public:
virtual ~IH2Storage()=default;
virtual Status mount()=0; virtual bool isMounted() const=0; virtual void setOtaFreeze(bool)=0; virtual bool isOtaFrozen() const=0; virtual JournalState journalState() const=0;
virtual AdmissionInfo checkAdmission(const std::string&,uint64_t,uint64_t,bool,bool) const=0;
virtual Status saveCheckpoint(const std::string&,const Checkpoint&)=0;
virtual Status loadCheckpoint(const std::string&,const std::string&,Checkpoint&,bool* = nullptr)=0;
virtual Status migrateLegacy(const std::string&,const std::string&,const std::string&,bool,const std::string&,Checkpoint&)=0;
virtual Status enqueueOutbox(const std::string&,const OutboxItem&)=0;
virtual Status commitAtomic(const std::string&,const Checkpoint&,const OutboxItem*)=0;
virtual Status recoverJournal(const std::string&)=0;
virtual Status listOutbox(const std::string&,std::vector<OutboxItem>&) const=0;
virtual Status nextPendingMove(const std::string&, const std::string&, OutboxItem&) const {
 return Status::AuthRequired;
}
virtual Status applyAck(const std::string&,const AckInfo&,Checkpoint*)=0;
virtual Status markOutboxState(const std::string&,const std::string&,OutboxState,int32_t)=0;
virtual Status rebuildOutbox(const std::string&)=0;
virtual Status saveCloudRecord(const std::string&,const CloudSyncRecord&)=0;
virtual Status loadCloudRecord(const std::string&,const std::string&,const std::string&,CloudSyncRecord&) const=0;
virtual Status writeSdSlice(const std::string&,bool,const std::string&,const uint8_t*,size_t,uint64_t)=0;
virtual Status finishSdExport(const std::string&, const std::string&, uint32_t, uint32_t) {
 return Status::NoMedia;
}
virtual Status runLifecycleOp(const std::string&,const std::string&,CleanupOp,bool=false)=0;
};}
