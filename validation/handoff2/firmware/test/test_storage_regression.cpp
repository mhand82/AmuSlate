#define AMUSLATE_H2_TEST
#include "../src/core/h2_storage.cpp"
#include <cassert>
#include <iostream>
using namespace amuslate;
int main(){
 H2StorageRepo r; assert(r.mount()==Status::Ok);
 Checkpoint a; a.ownerAccountId="alice";a.matchId="match";a.publicJson="alice data";
 Checkpoint b=a;b.ownerAccountId="bob";b.publicJson="bob data";
 assert(r.saveCheckpoint("alice",a)==Status::Ok);assert(r.saveCheckpoint("bob",b)==Status::Ok);
 Checkpoint got;assert(r.loadCheckpoint("alice","match",got,nullptr)==Status::Ok && got.publicJson==a.publicJson);
 assert(r.loadCheckpoint("bob","match",got,nullptr)==Status::Ok && got.publicJson==b.publicJson);
 assert(r.saveCheckpoint("bob",a)==Status::AccountMismatch);
 OutboxItem item;item.ownerAccountId="alice";item.matchId="match";item.actionId="action";item.payloadJson="move";
 a.stateVersion=2;assert(r.commitAtomic("alice",a,&item)==Status::Ok);
 a.stateVersion=3;assert(r.saveCheckpoint("alice",a)==Status::Ok);
 auto old=a;old.stateVersion=2;assert(r.commitAtomic("alice",old,&item)==Status::Ok);
 item.payloadJson="conflict";assert(r.commitAtomic("alice",old,&item)==Status::BadCrc);
 assert(r.loadCheckpoint("alice","match",got,nullptr)==Status::Ok && got.stateVersion==3);
 r.corruptPrimaryForTest("alice","match");bool backup=false;assert(r.loadCheckpoint("alice","match",got,&backup)==Status::Ok && backup && got.stateVersion==2);
 r.setOtaFreeze(true);assert(r.saveCheckpoint("alice",a)==Status::OtaFreeze);assert(r.commitAtomic("alice",a,nullptr)==Status::OtaFreeze);
 r.setOtaFreeze(false);item.actionId="large";item.payloadJson=std::string(kMaxOutboxBytes-4,'x');assert(r.enqueueOutbox("alice",item)==Status::Ok);
 item.actionId="overflow";item.payloadJson="x";assert(r.enqueueOutbox("alice",item)==Status::NoSpace);
 assert(r.runLifecycleOp("bob","alice",CleanupOp::FactoryReset,false)==Status::AuthRequired);
 AckInfo ack;ack.ownerAccountId="bob";ack.matchId="match";ack.actionId="action";ack.accepted=true;ack.serverVersion=2;
 assert(r.applyAck("alice",ack,&a)==Status::AccountMismatch);
 ack.ownerAccountId="alice";ack.serverVersion=4;assert(r.applyAck("alice",ack,&a)==Status::BadVersion && a.stateVersion==3);
 // Simulated interrupted transactions; no physical persistence implied.
 H2StorageRepo j; assert(j.mount()==Status::Ok);
 a.stateVersion=1; assert(j.saveCheckpoint("alice",a)==Status::Ok);
 auto next=a; next.stateVersion=2;
 OutboxItem move; move.ownerAccountId="alice";move.matchId="match";move.actionId="recover";move.payloadJson="move";
 j.stageCommittedForTest(next,&move);
 assert(j.recoverJournal("bob")==Status::AccountMismatch);
 assert(j.saveCheckpoint("alice",next)==Status::IoFail);
 assert(j.commitAtomic("alice",next,&move)==Status::IoFail);
 std::vector<OutboxItem> queued; assert(j.listOutbox("alice",queued)==Status::IoFail);
 j.setOtaFreeze(true); assert(j.recoverJournal("alice")==Status::OtaFreeze);
 j.setOtaFreeze(false); assert(j.recoverJournal("alice")==Status::Ok);
 assert(j.loadCheckpoint("alice","match",got,nullptr)==Status::Ok && got.stateVersion==2);
 assert(j.listOutbox("alice",queued)==Status::Ok && queued.size()==1);
 assert(j.recoverJournal("alice")==Status::Ok);
 auto conflict=move; conflict.payloadJson="different";next.stateVersion=3;
 j.stageCommittedForTest(next,&conflict);
 assert(j.recoverJournal("alice")==Status::BadCrc && j.journalState()==JournalState::Committed);
 assert(j.loadCheckpoint("alice","match",got,nullptr)==Status::Ok && got.stateVersion==2);
 H2StorageRepo k;assert(k.mount()==Status::Ok);assert(k.saveCheckpoint("alice",a)==Status::Ok);
 k.stageCommittedForTest(next,&move,true);
 assert(k.recoverJournal("alice")==Status::BadCrc && k.journalState()==JournalState::Committed);
 assert(k.loadCheckpoint("alice","match",got,nullptr)==Status::Ok && got.stateVersion==1);
 H2StorageRepo q;assert(q.mount()==Status::Ok);q.forcePreparedJournalForTest("alice","match",next);
 q.setOtaFreeze(true);assert(q.recoverJournal("alice")==Status::OtaFreeze);
 q.setOtaFreeze(false);assert(q.recoverJournal("alice")==Status::Ok && q.journalState()==JournalState::None);
 assert(q.loadCheckpoint("alice","match",got,nullptr)==Status::NotFound);
 H2StorageRepo limits; assert(limits.mount()==Status::Ok);
 for(size_t i=0;i<kMaxConcurrentMatches;++i){auto c=a;c.matchId="slot"+std::to_string(i);assert(limits.saveCheckpoint("alice",c)==Status::Ok);}
 auto ninth=a;ninth.matchId="ninth";assert(limits.saveCheckpoint("alice",ninth)==Status::NoSpace);assert(limits.commitAtomic("alice",ninth,nullptr)==Status::NoSpace);
 auto existing=a;existing.matchId="slot0";assert(limits.saveCheckpoint("alice",existing)==Status::Ok);
 H2StorageRepo small(kLittleFsReserveBytes+65535);assert(small.mount()==Status::Ok);assert(small.saveCheckpoint("alice",a)==Status::NoSpace);
 std::cout<<"H2_CAPACITY_LIMITS_PASS\n";
 std::cout<<"H2_JOURNAL_REGRESSION_PASSED\n";
 std::cout<<"H2_STORAGE_REGRESSION_PASSED\n";
}
