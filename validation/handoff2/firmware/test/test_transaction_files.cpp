#include "amuslate/h2_transaction_files.h"
#include "amuslate/h2_checkpoint_files.h"
#include "h2_mutation_cut.h"
#include <cassert>
#include <map>
#include <iostream>
using namespace amuslate;
struct Fake: H2DurableFiles {
 std::map<std::string,std::string>& disk; int fail=0; uint64_t cap=1048576; bool failRemove=false; bool failCommitRemove=false; std::string failReplacePath;
 explicit Fake(std::map<std::string,std::string>& d):disk(d){}
 bool capacity(uint64_t& t,uint64_t& u) override{t=cap;u=0;for(auto& kv:disk)u+=kv.second.size();return true;}
 bool mount() override{return true;}
 bool exists(const std::string& p) override{return disk.count(p);}
 bool read(const std::string& p,std::string& d,size_t l) override{if(fail==2||!exists(p)||disk.at(p).size()>l)return false;d=disk.at(p);return true;}
 bool write(const std::string& p,const std::string& d) override{disk[p]=fail==1?d.substr(0,1):d;return fail!=1;}
 bool replace(const std::string& a,const std::string& b) override{if(fail==3||b==failReplacePath)return false;disk[b]=disk.at(a);disk.erase(a);return true;}
 bool remove(const std::string& p) override{if((failRemove&&p=="/h2o_0")||(failCommitRemove&&p=="/h2txn"))return false;disk.erase(p);return true;}
};

namespace {
Status recoverAndDiscardStaging(H2TransactionFiles& transaction) {
    const auto recovered = transaction.recover();
    return recovered == Status::Ok ? transaction.discardInactiveStaging() : recovered;
}

void assertAckAfterReboot(std::map<std::string, std::string>& disk, const Checkpoint& original,
                         const OutboxItem& action, const AckInfo& ack, bool published) {
    Fake reboot(disk);
    H2TransactionFiles recovered(reboot);
    assert(recoverAndDiscardStaging(recovered) == Status::Ok);
    assert(recoverAndDiscardStaging(recovered) == Status::Ok);
    assert(disk.count("/h2ack") == 0);
    assert(disk.count("/h2ack_c") == 0 && disk.count("/h2ack_o") == 0);
    assert(disk.count("/h2ack.stage") == 0);
    assert(disk.count("/h2ack_c.stage") == 0 && disk.count("/h2ack_o.stage") == 0);

    H2CheckpointFiles checkpoints(reboot);
    Checkpoint restored;
    assert(checkpoints.load(original.ownerAccountId, original.matchId, restored) == Status::Ok);
    assert(restored.stateVersion == original.stateVersion);
    assert(restored.publicJson == original.publicJson && restored.privateJson == original.privateJson);
    assert(restored.ackedCloudVersion == (published ? ack.serverVersion : original.ackedCloudVersion));
    assert(restored.activeSeat == (published ? ack.activeSeat : original.activeSeat));
    OutboxItem pending;
    assert(recovered.read(action.ownerAccountId, 0, pending) ==
           (published ? Status::NotFound : Status::Ok));
    if (!published) {
        assert(pending.actionId == action.actionId && pending.payloadJson == action.payloadJson);
        assert(pending.expectedVersion == action.expectedVersion && pending.state == OutboxState::Pending);
        assert(recovered.acknowledge(action.ownerAccountId, ack) == Status::Ok);
        assert(recoverAndDiscardStaging(recovered) == Status::Ok);
        assert(recovered.read(action.ownerAccountId, 0, pending) == Status::NotFound);
    }
}

void testAckPowerCutMatrix() {
    std::map<std::string, std::string> initial;
    Fake files(initial);
    H2CheckpointFiles checkpoints(files);
    H2TransactionFiles transaction(files);
    Checkpoint original;
    original.ownerAccountId = "alice";
    original.matchId = "matrix";
    original.stateVersion = 2;
    original.ackedCloudVersion = 1;
    original.activeSeat = 1;
    original.publicJson = "{\"position\":2}";
    original.privateJson = "{\"seat\":1}";
    assert(checkpoints.save("alice", original) == Status::Ok);
    OutboxItem action;
    action.ownerAccountId = "alice";
    action.matchId = original.matchId;
    action.actionId = "durable_action";
    action.expectedVersion = 1;
    action.payloadJson = "{\"action\":\"original\"}";
    assert(transaction.enqueue("alice", action) == Status::Ok);
    const AckInfo ack{"alice", original.matchId, action.actionId, 2, 3, true, false};

    auto complete = initial;
    CutFiles<Fake> counted(complete);
    H2TransactionFiles normal(counted);
    assert(normal.acknowledge("alice", ack) == Status::Ok);
    assert(counted.mutations() > 0);
    assertAckAfterReboot(complete, original, action, ack, true);

    size_t recoveryCuts = 0;
    for (size_t cut = 1; cut <= counted.mutations(); ++cut) {
        auto interrupted = initial;
        CutFiles<Fake> cutFiles(interrupted, cut);
        H2TransactionFiles inFlight(cutFiles);
        try {
            inFlight.acknowledge("alice", ack);
            assert(false && "expected simulated power cut");
        } catch (const SimulatedPowerCut&) {}

        const bool published = interrupted.count("/h2ack") || !interrupted.count("/h2o_0");
        auto recovered = interrupted;
        CutFiles<Fake> countRecovery(recovered);
        H2TransactionFiles firstBoot(countRecovery);
        assert(recoverAndDiscardStaging(firstBoot) == Status::Ok);
        for (size_t again = 1; again <= countRecovery.mutations(); ++again) {
            auto twiceInterrupted = interrupted;
            CutFiles<Fake> cutRecovery(twiceInterrupted, again);
            H2TransactionFiles interruptedBoot(cutRecovery);
            try {
                recoverAndDiscardStaging(interruptedBoot);
                assert(false && "expected simulated recovery power cut");
            } catch (const SimulatedPowerCut&) {}
            assertAckAfterReboot(twiceInterrupted, original, action, ack, published);
            ++recoveryCuts;
        }
        assertAckAfterReboot(interrupted, original, action, ack, published);
    }
    assert(recoveryCuts > 0);
    std::cout << "H2_ACK_POWER_CUT_MATRIX_PASS " << counted.mutations()
              << " initial cuts, " << recoveryCuts << " recovery cuts\n";
}

void testOutboxPublicationAndRetry() {
    std::map<std::string, std::string> initial;
    Fake files(initial);
    H2TransactionFiles setup(files);
    OutboxItem existing;
    existing.ownerAccountId = "alice";
    existing.matchId = "match";
    existing.actionId = "same-id";
    existing.payloadJson = "{\"owner\":\"alice\"}";
    assert(setup.enqueue("alice", existing) == Status::Ok);
    const auto originalBytes = initial.at("/h2o_0");
    OutboxItem action = existing;
    action.ownerAccountId = "bob";
    action.expectedVersion = 7;
    action.payloadJson = "{\"owner\":\"bob\",\"action\":42}";

    auto complete = initial;
    CutFiles<Fake> counted(complete);
    H2TransactionFiles normal(counted);
    assert(normal.enqueue("bob", action) == Status::Ok);
    const auto actionBytes = complete.at("/h2o_1");
    size_t recoveryCuts = 0;
    for (size_t cut = 1; cut <= counted.mutations(); ++cut) {
        auto interrupted = initial;
        CutFiles<Fake> cutFiles(interrupted, cut);
        H2TransactionFiles publishing(cutFiles);
        try {
            publishing.enqueue("bob", action);
            assert(false && "expected simulated outbox interruption");
        } catch (const SimulatedPowerCut&) {}

        assert(!interrupted.count("/h2o_1") && interrupted.at("/h2o_0") == originalBytes);
        if (interrupted.count("/h2o_1.stage")) {
            CutFiles<Fake> recoveryFiles(interrupted, 1);
            H2TransactionFiles interruptedBoot(recoveryFiles);
            try {
                recoverAndDiscardStaging(interruptedBoot);
                assert(false && "expected simulated stage cleanup interruption");
            } catch (const SimulatedPowerCut&) {}
            ++recoveryCuts;
        }
        Fake reboot(interrupted);
        H2TransactionFiles restored(reboot);
        assert(recoverAndDiscardStaging(restored) == Status::Ok);
        assert(recoverAndDiscardStaging(restored) == Status::Ok);
        assert(!interrupted.count("/h2o_1.stage"));
        OutboxItem loaded;
        assert(restored.read("bob", 1, loaded) == Status::NotFound);
        assert(restored.enqueue("bob", action) == Status::Ok);
        assert(interrupted.at("/h2o_1") == actionBytes);
        assert(interrupted.at("/h2o_0") == originalBytes);
    }

    auto torn = initial;
    Fake shortWrite(torn);
    H2TransactionFiles writing(shortWrite);
    shortWrite.fail = 1;
    assert(writing.enqueue("bob", action) == Status::IoFail);
    assert(torn.at("/h2o_1.stage").size() == 1 && !torn.count("/h2o_1"));
    Fake tornReboot(torn);
    H2TransactionFiles tornRecovery(tornReboot);
    assert(recoverAndDiscardStaging(tornRecovery) == Status::Ok);
    assert(torn == initial);
    assert(tornRecovery.enqueue("bob", action) == Status::Ok);
    assert(torn == complete);

    CutFiles<Fake> fullReboot(complete);
    fullReboot.cap = kLittleFsReserveBytes;
    H2TransactionFiles full(fullReboot);
    assert(full.enqueue("bob", action) == Status::Ok);
    auto changed = action;
    ++changed.expectedVersion;
    assert(full.enqueue("bob", changed) == Status::BadArg);
    assert(full.enqueue("alice", action) == Status::AccountMismatch);
    changed = action;
    changed.actionId = "new-id";
    assert(full.enqueue("bob", changed) == Status::NoSpace);
    assert(fullReboot.mutations() == 0);
    assert(complete.at("/h2o_1") == actionBytes && complete.at("/h2o_0") == originalBytes);
    assert(!complete.count("/h2o_1.stage") && !complete.count("/h2o_2"));
    std::cout << "H2_OUTBOX_POWER_CUT_MATRIX_PASS " << counted.mutations()
              << " initial cuts, " << recoveryCuts << " recovery cuts, 1 torn write\n";
}

void testAtomicCommitPowerCutMatrix() {
    std::map<std::string, std::string> initial;
    Fake files(initial);
    H2CheckpointFiles checkpoints(files);
    H2TransactionFiles setup(files);
    Checkpoint previous;
    previous.ownerAccountId = "alice";
    previous.matchId = "match";
    previous.ackedCloudVersion = 1;
    previous.publicJson = "{\"turn\":1}";
    previous.privateJson = "{\"hand\":\"previous\"}";
    assert(checkpoints.save("alice", previous) == Status::Ok);
    auto next = previous;
    ++next.stateVersion;
    next.activeSeat = 2;
    next.publicJson = "{\"turn\":2}";
    next.privateJson = "{\"hand\":\"next\"}";
    OutboxItem action;
    action.ownerAccountId = "alice";
    action.matchId = next.matchId;
    action.actionId = "move";
    action.expectedVersion = previous.stateVersion;
    action.payloadJson = "{\"move\":42,\"private\":\"original\"}";
    auto unrelated = action;
    unrelated.ownerAccountId = "bob";
    unrelated.payloadJson = "{\"move\":10}";
    assert(setup.enqueue("bob", unrelated) == Status::Ok);

    auto complete = initial;
    CutFiles<Fake> counted(complete);
    H2TransactionFiles normal(counted);
    assert(normal.commit("alice", next, action) == Status::Ok);
    const size_t publicationCuts = counted.mutations();
    assert(publicationCuts > 0);
    assert(recoverAndDiscardStaging(normal) == Status::Ok);
    const auto verify = [&](std::map<std::string, std::string> disk, bool published) {
        Fake rebooted(disk);
        H2TransactionFiles recovered(rebooted);
        assert(recoverAndDiscardStaging(recovered) == Status::Ok);
        assert(recoverAndDiscardStaging(recovered) == Status::Ok);
        assert(disk == (published ? complete : initial));
        OutboxItem pending;
        assert(recovered.read("bob", 0, pending) == Status::Ok);
        assert(pending.payloadJson == unrelated.payloadJson);
        assert(recovered.read("alice", 1, pending) == (published ? Status::Ok : Status::NotFound));
        if (published) {
            assert(pending.actionId == action.actionId && pending.expectedVersion == action.expectedVersion);
            assert(pending.payloadJson == action.payloadJson);
        }
    };

    size_t recoveryCuts = 0;
    for (size_t cut = 1; cut <= publicationCuts; ++cut) {
        auto interrupted = initial;
        CutFiles<Fake> cutFiles(interrupted, cut);
        H2TransactionFiles committing(cutFiles);
        try {
            committing.commit("alice", next, action);
            assert(false && "expected simulated commit interruption");
        } catch (const SimulatedPowerCut&) {}
        const bool published = interrupted.count("/h2txn");
        OutboxItem blocked;
        if (published) assert(committing.read("alice", 1, blocked) == Status::IoFail);

        auto countDisk = interrupted;
        CutFiles<Fake> countRecovery(countDisk);
        H2TransactionFiles firstBoot(countRecovery);
        assert(recoverAndDiscardStaging(firstBoot) == Status::Ok);
        for (size_t again = 1; again <= countRecovery.mutations(); ++again) {
            auto secondDisk = interrupted;
            CutFiles<Fake> cutRecovery(secondDisk, again);
            H2TransactionFiles interruptedBoot(cutRecovery);
            try {
                recoverAndDiscardStaging(interruptedBoot);
                assert(false && "expected simulated commit recovery interruption");
            } catch (const SimulatedPowerCut&) {}
            verify(secondDisk, published);
            ++recoveryCuts;
        }
        verify(interrupted, published);
    }

    auto pendingMarker = initial;
    Fake pendingFiles(pendingMarker);
    H2TransactionFiles pendingCommit(pendingFiles);
    pendingFiles.failCommitRemove = true;
    assert(pendingCommit.commit("alice", next, action) == Status::IoFail);
    assert(pendingMarker.at("/h2o_1") == complete.at("/h2o_1"));
    Fake retryFiles(pendingMarker);
    retryFiles.failReplacePath = "/h2o_1";
    H2TransactionFiles retry(retryFiles);
    assert(recoverAndDiscardStaging(retry) == Status::Ok);
    assert(pendingMarker == complete);
    std::cout << "H2_ATOMIC_COMMIT_POWER_CUT_MATRIX_PASS " << publicationCuts
              << " initial cuts, " << recoveryCuts << " recovery cuts\n";
}
}  // namespace
static void testCommitPublicationBoundaries() {
    Checkpoint checkpoint;
    checkpoint.ownerAccountId = "alice";
    checkpoint.matchId = "match";
    checkpoint.publicJson = "before";
    OutboxItem action;
    action.ownerAccountId = checkpoint.ownerAccountId;
    action.matchId = checkpoint.matchId;
    action.actionId = "move_1";
    action.payloadJson = "{\"private_state\":{\"original\":true}}";

    for (const char* failedPath : {"/h2txn", "/h2o_0", "/h2c_5_alice_match"}) {
        std::map<std::string, std::string> disk;
        Fake files(disk);
        H2CheckpointFiles saves(files);
        assert(saves.save("alice", checkpoint) == Status::Ok);

        auto next = checkpoint;
        ++next.stateVersion;
        next.publicJson = "after";
        action.expectedVersion = checkpoint.stateVersion;
        H2TransactionFiles transaction(files);
        files.failReplacePath = failedPath;
        assert(transaction.commit("alice", next, action) == Status::IoFail);

        Fake rebooted(disk);
        H2TransactionFiles recovered(rebooted);
        H2CheckpointFiles restored(rebooted);
        const bool committed = std::string(failedPath) != "/h2txn";
        OutboxItem pending;
        if (committed) assert(recovered.read("alice", 0, pending) == Status::IoFail);
        assert(recovered.recover() == Status::Ok);
        assert(recovered.recover() == Status::Ok);

        Checkpoint loaded;
        assert(restored.load("alice", "match", loaded) == Status::Ok);
        assert(loaded.publicJson == (committed ? "after" : "before"));
        assert(recovered.read("alice", 0, pending) == (committed ? Status::Ok : Status::NotFound));
        if (committed) {
            assert(pending.actionId == action.actionId);
            assert(pending.expectedVersion == action.expectedVersion);
            assert(pending.payloadJson == action.payloadJson);
            auto staleAction = action;
            staleAction.actionId = "stale_move";
            assert(recovered.commit("alice", checkpoint, staleAction) == Status::BadVersion);
            assert(!disk.count("/h2txn"));
            assert(recovered.read("alice", 1, staleAction) == Status::NotFound);
        }
    }
    std::cout << "H2_COMMIT_PUBLICATION_BOUNDARIES_PASS\n";
}

static void testLargeAckRecovery() {
    std::map<std::string, std::string> disk;
    Fake files(disk);
    H2CheckpointFiles saves(files);
    H2TransactionFiles transaction(files);
    Checkpoint checkpoint;
    checkpoint.ownerAccountId = "alice";
    checkpoint.matchId = "match";
    checkpoint.publicJson.assign(16384, 'p');
    checkpoint.privateJson.assign(8192, 's');
    assert(saves.save("alice", checkpoint) == Status::Ok);

    OutboxItem action;
    action.ownerAccountId = checkpoint.ownerAccountId;
    action.matchId = checkpoint.matchId;
    action.actionId = "large";
    action.payloadJson.assign(kMaxOutboxBytes, 'm');
    assert(transaction.enqueue("alice", action) == Status::Ok);
    assert(transaction.checkNewSlot(0) == Status::Ok);
    assert(transaction.checkNewSlot(1) == Status::NoSpace);
    assert(transaction.enqueue("alice", action) == Status::Ok);
    auto changed = action;
    changed.payloadJson.back() = 'x';
    assert(transaction.enqueue("alice", changed) == Status::BadArg);
    changed.ownerAccountId = "bob";
    changed.payloadJson = "x";
    assert(transaction.enqueue("bob", changed) == Status::NoSpace);
    disk.at("/h2o_0").back() ^= 1;
    assert(transaction.checkNewSlot(0) == Status::Corrupted);
    assert(transaction.enqueue("bob", changed) == Status::Corrupted);
    disk.at("/h2o_0").back() ^= 1;

    // H2O1 has no state or last-error fields. Keep its original size accounting.
    const auto current = disk.at("/h2o_0");
    auto& legacy = disk.at("/h2o_0");
    legacy[3] = '1';
    legacy.erase(24, 5);
    legacy.resize(legacy.size() - 4);
    const auto crc = computeCrc32(reinterpret_cast<const uint8_t*>(legacy.data()), legacy.size());
    for (int shift = 24; shift >= 0; shift -= 8) {
        legacy.push_back(static_cast<char>((crc >> shift) & 0xffU));
    }
    OutboxItem decoded;
    assert(transaction.read("alice", 0, decoded) == Status::Ok);
    assert(decoded.payloadJson == action.payloadJson && decoded.state == OutboxState::Pending);
    assert(transaction.checkNewSlot(1) == Status::NoSpace);
    legacy = current;
    AckInfo ack;
    ack.ownerAccountId = action.ownerAccountId;
    ack.matchId = action.matchId;
    ack.actionId = action.actionId;
    ack.accepted = true;
    ack.serverVersion = 1;
    files.failReplacePath = "/h2c_5_alice_match";
    assert(transaction.acknowledge("alice", ack) == Status::IoFail);
    assert(disk.count("/h2ack") && disk.count("/h2o_0"));

    Fake reboot(disk);
    H2TransactionFiles recovery(reboot);
    disk.at("/h2o_0").back() ^= 1;
    assert(recovery.recover() == Status::Corrupted);
    assert(disk.count("/h2ack") && disk.count("/h2o_0"));
    disk.at("/h2o_0").back() ^= 1;
    assert(recovery.recover() == Status::Ok);
    assert(recovery.recover() == Status::Ok);
    assert(!disk.count("/h2ack") && !disk.count("/h2o_0"));
    Checkpoint restored;
    H2CheckpointFiles recoveredSaves(reboot);
    assert(recoveredSaves.load("alice", "match", restored) == Status::Ok);
    assert(restored.ackedCloudVersion == 1);
    assert(restored.publicJson == checkpoint.publicJson && restored.privateJson == checkpoint.privateJson);
    std::cout << "H2_LARGE_ACK_RECOVERY_PASS\n";
}

int main(){testAtomicCommitPowerCutMatrix();testOutboxPublicationAndRetry();testAckPowerCutMatrix();testCommitPublicationBoundaries();testLargeAckRecovery();std::map<std::string,std::string> disk;Fake f(disk);H2TransactionFiles t(f);Checkpoint c;c.ownerAccountId="alice";c.matchId="match";c.publicJson="new";OutboxItem x;x.ownerAccountId="alice";x.matchId="match";x.actionId="action";x.payloadJson="move";assert(t.commit("bob",c,x)==Status::AccountMismatch);assert(t.commit("alice",c,x)==Status::Ok);Fake reboot(disk);H2TransactionFiles r(reboot);OutboxItem got;assert(r.read("alice",0,got)==Status::Ok&&got.payloadJson=="move");assert(r.read("bob",0,got)==Status::AccountMismatch);assert(r.commit("alice",c,x)==Status::Ok);assert(r.read("alice",1,got)==Status::NotFound);reboot.failCommitRemove=true;assert(r.commit("alice",c,x)==Status::IoFail);auto marker=disk.at("/h2txn");disk["/h2txn"].back()^=1;assert(r.recover()==Status::Corrupted);disk["/h2txn"]=marker;auto staged=disk.at("/h2txn_c");disk["/h2txn_c"].back()^=1;assert(r.recover()==Status::Corrupted);disk["/h2txn_c"]=staged;reboot.failCommitRemove=false;assert(r.recover()==Status::Ok);std::cout<<"H2_COMMIT_BINDING_PASS\n";assert(r.read("alice",1,got)==Status::NotFound);disk["/h2o_0"].back()^=1;assert(r.read("alice",0,got)==Status::Corrupted);disk["/h2o_0"].back()^=1;AckInfo ack;ack.ownerAccountId="alice";ack.matchId="match";ack.actionId="action";ack.serverVersion=1;ack.accepted=true;assert(r.acknowledge("bob",ack)==Status::AccountMismatch);reboot.cap=131072;assert(r.acknowledge("alice",ack)==Status::NoSpace);reboot.cap=1048576;reboot.failRemove=true;assert(r.acknowledge("alice",ack)==Status::IoFail);assert(r.read("alice",0,got)==Status::IoFail);Fake again(disk);H2TransactionFiles recovered(again);assert(recovered.recover()==Status::Ok);assert(recovered.read("alice",0,got)==Status::NotFound);H2CheckpointFiles saves(again);Checkpoint saved;assert(saves.load("alice","match",saved)==Status::Ok&&saved.ackedCloudVersion==1);assert(recovered.recover()==Status::Ok);assert(recovered.commit("alice",c,x)==Status::BadVersion);assert(!disk.count("/h2txn"));c=saved;assert(recovered.commit("alice",c,x)==Status::Ok);AckInfo stale=ack;stale.accepted=false;stale.stale40001=true;assert(recovered.acknowledge("bob",stale)==Status::AccountMismatch);again.fail=3;assert(recovered.acknowledge("alice",stale)==Status::IoFail);again.fail=0;assert(recovered.read("alice",0,got)==Status::Ok&&got.state==OutboxState::Pending);assert(recovered.acknowledge("alice",stale)==Status::Ok);Fake finalBoot(disk);H2TransactionFiles finalRepo(finalBoot);assert(finalRepo.read("alice",0,got)==Status::Ok&&got.state==OutboxState::StaleConflict&&got.lastError==40001&&got.payloadJson=="move");assert(finalRepo.commit("alice",c,x)==Status::BadArg);assert(finalRepo.markConflict("alice","match","action",42501)==Status::Ok);assert(finalRepo.read("alice",0,got)==Status::Ok&&got.lastError==42501);std::cout<<"H2_PERSISTENT_CONFLICT_PASS\n";std::cout<<"H2_DURABLE_ACK_CAPACITY_PASS\n";std::cout<<"H2_TRANSACTION_COMPONENT_PASS\n";}
