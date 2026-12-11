#include "amuslate/h2_transaction_files.h"
#include "amuslate/h2_checkpoint_files.h"
#include "amuslate/h2_sign_in_screen.h"
#include "amuslate/amuslate_hal.h"
#include "h2_mutation_cut.h"
#include <cassert>
#include <cstring>
#include <map>
#include <iostream>
using namespace amuslate;
struct Fake: H2DurableFiles {
 std::map<std::string,std::string>& disk; int fail=0; uint64_t cap=1048576; bool failRemove=false; bool failCleanup=false; bool failCommitRemove=false; bool failRemovePin=false;
 explicit Fake(std::map<std::string,std::string>& d):disk(d){}
 bool capacity(uint64_t& t,uint64_t& u) override{t=cap;u=0;for(auto& kv:disk)u+=kv.second.size();return true;}
 bool checkpointSlots(size_t& n) override {return checkpointSlots(n, {});}
 bool checkpointSlots(size_t& n, const CheckpointExclusion& exclude) override {
  n=0;
  for (const auto& entry : disk) {
   const auto& path = entry.first;
   if (path.compare(0,5,"/h2c_") != 0) continue;
   if (path.size() >= 6 && path.substr(path.size()-6) == ".stage") continue;
   const bool backup = path.size() >= 4 && path.substr(path.size()-4) == ".bak";
   if (backup && disk.count(path.substr(0,path.size()-4))) continue;
   if (backup || !exclude || !exclude(path)) ++n;
  }
  return true;
 }
 bool firstWithPrefix(const std::string& prefix,std::string& p) override{p.clear();for(auto& kv:disk)if(kv.first.compare(0,prefix.size(),prefix)==0){p=kv.first;break;}return true;}
 bool mount() override{return true;}
 bool exists(const std::string& p) override{return disk.count(p);}
 bool read(const std::string& p,std::string& d,size_t l) override{if(fail==2||!exists(p)||disk.at(p).size()>l)return false;d=disk.at(p);return true;}
 bool write(const std::string& p,const std::string& d) override{disk[p]=fail==1?d.substr(0,1):d;return fail!=1;}
 bool replace(const std::string& a,const std::string& b) override{if(fail==3)return false;disk[b]=disk.at(a);disk.erase(a);return true;}
 std::string blockedRemoval;
 bool remove(const std::string& p) override{if(p==blockedRemoval||(failRemovePin&&p.compare(0,7,"/h2pin_")==0)||(failCleanup&&p.compare(0,5,"/h2c_")==0)||(failRemove&&p=="/h2o_0")||(failCommitRemove&&p=="/h2txn"))return false;disk.erase(p);return true;}
};
#include "amuslate/h2_persistent_storage.h"
#include "amuslate/h2_protected_pin.h"
#include "amuslate/h2_console_startup.h"

static void testAccountCleanupStaging() {
    std::map<std::string, std::string> disk;
    Fake files(disk);
    H2PersistentStorage storage(files);
    assert(storage.mount() == Status::Ok);

    Checkpoint checkpoint;
    checkpoint.ownerAccountId = "bob";
    checkpoint.matchId = "match";
    assert(storage.saveCheckpoint("bob", checkpoint) == Status::Ok);
    checkpoint.ownerAccountId = "alice";
    checkpoint.stateVersion = 1;
    checkpoint.privateJson = "private state";
    OutboxItem action;
    action.ownerAccountId = "alice";
    action.matchId = "match";
    action.actionId = "action";
    action.payloadJson = "queued request";
    assert(storage.commitAtomic("alice", checkpoint, &action) == Status::Ok);
    assert(storage.runLifecycleOp("alice", "alice", CleanupOp::RemoveAccountFromConsole) ==
           Status::AuthRequired);

    AckInfo ack;
    ack.ownerAccountId = "alice";
    ack.matchId = "match";
    ack.actionId = "action";
    ack.serverVersion = 1;
    ack.accepted = true;
    assert(storage.applyAck("alice", ack, nullptr) == Status::Ok);
    for (const auto* path : {"/h2txn_c", "/h2txn_o", "/h2ack_c", "/h2ack_o"}) {
        assert(disk.count(path) == 1);
        disk[std::string(path) + ".stage"] = "partial private payload";
    }
    disk["/h2txn.stage"] = "partial marker";
    disk["/h2ack.stage"] = "partial marker";
    disk["/h2o_0.stage"] = "partial queued request";

    files.blockedRemoval = "/h2ack_c";
    assert(storage.runLifecycleOp("alice", "alice", CleanupOp::RemoveAccountFromConsole) ==
           Status::IoFail);
    assert(!storage.isMounted());
    assert(disk.count("/h2cleanup") == 1);
    assert(disk.count("/h2ack_c") == 1);
    Fake reboot(disk);
    H2PersistentStorage recovered(reboot);
    assert(recovered.mount() == Status::Ok);
    assert(disk.count("/h2cleanup") == 0);
    assert(disk.count("/h2o_0.stage") == 0);
    for (const auto& entry : disk) {
        assert(entry.first.compare(0, 6, "/h2txn") != 0);
        assert(entry.first.compare(0, 6, "/h2ack") != 0);
    }
    assert(recovered.loadCheckpoint("alice", "match", checkpoint) == Status::NotFound);
    assert(recovered.loadCheckpoint("bob", "match", checkpoint) == Status::Ok);
    std::cout << "H2_PRIVATE_STAGING_CLEANUP_PASS\n";
}

namespace {
using CleanupDisk = std::map<std::string, std::string>;

struct CleanupVault final : IH2AccountCredentialsCleanup {
    CleanupDisk& credentials;
    CutFiles<Fake>& files;
    CleanupVault(CleanupDisk& credentials, CutFiles<Fake>& files)
        : credentials(credentials), files(files) {}
    Status eraseAccountCredentials(const std::string& account) override {
        if (credentials.count(account)) {
            files.beforeMutation();
            credentials.erase(account);
        }
        return Status::Ok;
    }
};

void verifyCleanupAfterRestart(CleanupDisk disk, CleanupDisk credentials, bool published) {
    CutFiles<Fake> files(disk);
    CleanupVault vault(credentials, files);
    H2PersistentStorage storage(files, &vault);
    assert(storage.mount() == Status::Ok);
    assert(storage.mount() == Status::Ok);
    assert(!disk.count("/h2cleanup") && !disk.count("/h2cleanup.stage"));

    Checkpoint state;
    const auto expected = published ? Status::NotFound : Status::Ok;
    assert(storage.loadCheckpoint("alice", "shared", state) == expected);
    assert(disk.count("/h2c_5_alice_shared.bak") == !published);
    assert(disk.count("/h2pin_5_alice_retry") == !published);
    assert(credentials.count("alice") == !published);
    CloudSyncRecord cloud;
    assert(storage.loadCloudRecord("alice", "game", "save", cloud) == expected);

    assert(storage.loadCheckpoint("alice2", "shared", state) == Status::Ok);
    assert(state.privateJson == "other-account");
    assert(storage.loadCloudRecord("alice2", "game", "save", cloud) == Status::Ok);
    assert(cloud.localRev == 10);
    assert(disk.at("/h2pin_6_alice2_retry") == "other-retry");
    assert(credentials.at("alice2") == "other-credential");
    std::vector<OutboxItem> actions;
    assert(storage.listOutbox("alice2", actions) == Status::Ok && actions.size() == 1);
    assert(actions.front().actionId == "queued-other" && actions.front().payloadJson == "exact request");
}

void testCleanupPowerCutMatrix() {
    CleanupDisk initial;
    CleanupDisk originalVault{{"alice", "fixture-credential"}, {"alice2", "other-credential"}};
    Fake files(initial);
    H2PersistentStorage storage(files);
    assert(storage.mount() == Status::Ok);
    Checkpoint checkpoint;
    checkpoint.ownerAccountId = "alice";
    checkpoint.matchId = "shared";
    checkpoint.privateJson = "fixture state";
    assert(storage.saveCheckpoint("alice", checkpoint) == Status::Ok);
    ++checkpoint.stateVersion;
    assert(storage.saveCheckpoint("alice", checkpoint) == Status::Ok);
    CloudSyncRecord cloud;
    cloud.ownerAccountId = "alice";
    cloud.gameId = "game";
    cloud.saveId = "save";
    assert(storage.saveCloudRecord("alice", cloud) == Status::Ok);
    initial["/h2pin_5_alice_retry"] = "fixture-retry";

    checkpoint.ownerAccountId = "alice2";
    checkpoint.privateJson = "other-account";
    assert(storage.saveCheckpoint("alice2", checkpoint) == Status::Ok);
    cloud.ownerAccountId = "alice2";
    cloud.localRev = 10;
    assert(storage.saveCloudRecord("alice2", cloud) == Status::Ok);
    initial["/h2pin_6_alice2_retry"] = "other-retry";
    OutboxItem action;
    action.ownerAccountId = "alice2";
    action.matchId = "shared";
    action.actionId = "queued-other";
    action.payloadJson = "exact request";
    assert(storage.enqueueOutbox("alice2", action) == Status::Ok);

    auto blockedDisk = initial;
    auto blockedCredentials = originalVault;
    CutFiles<Fake> blockedFiles(blockedDisk);
    CleanupVault blockedVault(blockedCredentials, blockedFiles);
    H2PersistentStorage blocked(blockedFiles, &blockedVault);
    assert(blocked.mount() == Status::Ok);
    action.ownerAccountId = "alice";
    action.actionId = "queued-target";
    assert(blocked.enqueueOutbox("alice", action) == Status::Ok);
    for (const auto state : {OutboxState::Pending, OutboxState::StaleConflict}) {
        if (state == OutboxState::StaleConflict) {
            assert(blocked.markOutboxState("alice", action.actionId, state, 40001) == Status::Ok);
        }
        const auto before = blockedDisk;
        assert(blocked.runLifecycleOp("alice", "alice", CleanupOp::RemoveAccountFromConsole) ==
               Status::AuthRequired);
        assert(blockedDisk == before && blockedCredentials == originalVault);
    }

    auto complete = initial;
    auto completeCredentials = originalVault;
    CutFiles<Fake> countFiles(complete);
    CleanupVault countVault(completeCredentials, countFiles);
    H2PersistentStorage normal(countFiles, &countVault);
    assert(normal.mount() == Status::Ok);
    assert(normal.runLifecycleOp("alice", "alice", CleanupOp::RemoveAccountFromConsole) == Status::Ok);
    verifyCleanupAfterRestart(complete, completeCredentials, true);

    size_t recoveryCuts = 0;
    for (size_t cut = 1; cut <= countFiles.mutations(); ++cut) {
        auto interrupted = initial;
        auto credentials = originalVault;
        CutFiles<Fake> cutFiles(interrupted, cut);
        CleanupVault vault(credentials, cutFiles);
        H2PersistentStorage removing(cutFiles, &vault);
        assert(removing.mount() == Status::Ok);
        try {
            removing.runLifecycleOp("alice", "alice", CleanupOp::RemoveAccountFromConsole);
            assert(false && "expected simulated cleanup interruption");
        } catch (const SimulatedPowerCut&) {}
        const bool published = interrupted.count("/h2cleanup");

        auto recovered = interrupted;
        auto recoveredCredentials = credentials;
        CutFiles<Fake> countRecovery(recovered);
        CleanupVault recoveryVault(recoveredCredentials, countRecovery);
        H2PersistentStorage firstBoot(countRecovery, &recoveryVault);
        assert(firstBoot.mount() == Status::Ok);
        for (size_t again = 1; again <= countRecovery.mutations(); ++again) {
            auto twiceInterrupted = interrupted;
            auto twiceCredentials = credentials;
            CutFiles<Fake> recoveryFiles(twiceInterrupted, again);
            CleanupVault retryVault(twiceCredentials, recoveryFiles);
            H2PersistentStorage interruptedBoot(recoveryFiles, &retryVault);
            try {
                interruptedBoot.mount();
                assert(false && "expected simulated recovery interruption");
            } catch (const SimulatedPowerCut&) {}
            verifyCleanupAfterRestart(twiceInterrupted, twiceCredentials, published);
            ++recoveryCuts;
        }
        verifyCleanupAfterRestart(interrupted, credentials, published);
    }
    assert(recoveryCuts > 0);
    std::cout << "H2_CLEANUP_POWER_CUT_MATRIX_PASS " << countFiles.mutations()
              << " initial cuts, " << recoveryCuts << " recovery cuts\n";
}
}  // namespace

struct TestSession final : IH2KernelSession {
    std::string account = "alice";
    bool unlocked = true;
    bool guest = false;
    Status sleepStatus = Status::Ok;
    Status wakeStatus = Status::Ok;

    bool canAccess(const std::string& actor) const override {
        return unlocked && actor == account;
    }
    bool isGuestSession() const override { return guest; }
    Status onWake(uint64_t) override { return wakeStatus; }
    Status onSleep() override { return sleepStatus; }
    Status switchAccount(const std::string& actor, bool guestSession, const std::string&,
                         uint64_t, bool failIo) override {
        if (failIo) return Status::IoFail;
        account = actor;
        guest = guestSession;
        return Status::Ok;
    }
    Status logout(bool, bool failIo) override {
        if (failIo) return Status::IoFail;
        unlocked = false;
        return Status::Ok;
    }
};

static void testKernelGates() {
    std::map<std::string, std::string> disk;
    Fake files(disk);
    H2PersistentStorage repo(files);
    TestSession session;
    H2Kernel kernel(repo, session);

    Checkpoint checkpoint;
    checkpoint.ownerAccountId = "alice";
    checkpoint.matchId = "match";
    checkpoint.privateJson = "private";
    Checkpoint loaded;
    RtcResume resume;

    session.unlocked = false;
    assert(kernel.boot("alice", nullptr, 1).code == Status::AuthRequired);
    assert(!kernel.playable());
    session.unlocked = true;
    session.wakeStatus = Status::IoFail;
    assert(kernel.boot("alice", nullptr, 1).code == Status::IoFail);
    session.wakeStatus = Status::Ok;
    disk["/h2txn"] = "invalid";
    assert(kernel.boot("alice", nullptr, 1).code == Status::Corrupted);
    assert(!kernel.playable());
    disk.erase("/h2txn");

    assert(kernel.boot("alice", nullptr, 1).canPlay);
    assert(kernel.saveMoveAndCheckpoint("alice", checkpoint, nullptr, 2) == Status::Ok);
    assert(kernel.loadMatch("bob", "match", loaded) == Status::AccountMismatch);
    session.unlocked = false;
    assert(kernel.loadMatch("alice", "match", loaded) == Status::AuthRequired);
    assert(loaded.privateJson.empty());
    assert(kernel.prepareSleep("alice", &checkpoint, 3, resume) == Status::AuthRequired);
    assert(!resume.valid);
    session.unlocked = true;

    files.fail = 3;
    assert(kernel.prepareSleep("alice", &checkpoint, 3, resume) == Status::IoFail);
    assert(!resume.valid);
    files.fail = 0;
    session.sleepStatus = Status::IoFail;
    assert(kernel.prepareSleep("alice", &checkpoint, 3, resume) == Status::IoFail);
    assert(!resume.valid && !kernel.playable());
    session.sleepStatus = Status::Ok;
    assert(kernel.boot("alice", nullptr, 3).canPlay);
    assert(kernel.prepareSleep("alice", &checkpoint, 4, resume) == Status::Ok);
    assert(!kernel.playable() && H2Kernel::checkRtcCrc(resume));
    auto malformed = resume;
    std::memset(malformed.accountId, 'a', sizeof(malformed.accountId));
    malformed.crc32 = H2Kernel::calcRtcCrc(malformed);
    assert(!kernel.boot("alice", &malformed, 4).silentRestored);
    assert(kernel.boot("alice", &resume, 4).silentRestored);
    assert(kernel.hapticsFired() == 1);

    assert(kernel.switchUser("bob", false, "", 5) == Status::Ok);
    assert(!kernel.playable());
    assert(kernel.boot("alice", &resume, 5).code == Status::AuthRequired);
    assert(kernel.boot("bob", &resume, 5).canPlay);
    assert(kernel.loadMatch("alice", "match", loaded) == Status::AccountMismatch);
    assert(kernel.loadMatch("bob", "match", loaded) == Status::NotFound);
    assert(kernel.logoutUser(true, true) == Status::IoFail);
    assert(!kernel.playable());
    std::cout << "H2_KERNEL_GATES_PASS\n";
}

struct TestPlayerAuth final : IH2PlayerAuth, IH2EmailCodeAuth {
    std::string subject = "bd387e3d-a470-490b-acd6-83d050f87ca1";
    uint64_t now = 100;
    uint64_t expiry = 130;
    Status revokeStatus = Status::Ok;
    unsigned revocations = 0;
    unsigned requests = 0;
    unsigned exchanges = 0;
    std::string issuedBearer = "player-credential";

    Status requestEmailCode(std::string_view email) override {
        assert(email == "player@example.com");
        ++requests;
        return Status::Ok;
    }
    Status exchangeEmailCode(std::string_view email, std::string_view code,
                             std::string& bearer) override {
        assert(email == "player@example.com");
        ++exchanges;
        bearer = issuedBearer;
        return code == "012345" ? Status::Ok : Status::AuthRequired;
    }

    Status verifyPlayer(std::string_view bearer, H2VerifiedPlayer& verified) override {
        if (bearer != "player-credential") return Status::AuthRequired;
        verified = {subject, expiry};
        return Status::Ok;
    }
    Status revokePlayer(std::string_view bearer) override {
        assert(bearer == "player-credential");
        ++revocations;
        return revokeStatus;
    }
    uint64_t trustedEpochSec() const override { return now; }
};

struct SignInSpi final : hal::SpiTransport {
    bool failPage = false;
    bool begin(int, int, int, int) override { return true; }
    bool writeCommand(uint8_t) override { return true; }
    bool writeData(const uint8_t*, size_t) override { return true; }
    bool beginGrayscalePlanePage(uint8_t, uint8_t) override { return !failPage; }
    bool waitBusy(uint32_t) override { return true; }
    void hardwareReset(int) override {}
};

struct SignInTouch final : hal::TouchHal {
    std::optional<TouchEvent> next;
    unsigned polls = 0;
    bool init(int, int) override { return true; }
    bool prepareWake(int) override { return true; }
    bool poll(TouchEvent& event) override {
        ++polls;
        if (!next) return false;
        event = *next;
        next.reset();
        return true;
    }
};

static void testVerifiedPlayerSession() {
    std::map<std::string, std::string> disk;
    Fake files(disk);
    H2PersistentStorage repo(files);
    TestPlayerAuth auth;
    const auto account = auth.subject;
    H2PlayerSession session(repo, auth);
    H2Kernel kernel(repo, session);
    H2ConsoleStartup startup(kernel, session);

    disk["/h2txn"] = "corrupt";
    assert(startup.startGuest().code == Status::Corrupted);
    assert(!kernel.playable());
    assert(startup.signIn("player-credential").code == Status::Corrupted);
    assert(!session.canAccess(account));
    assert(!kernel.playable());
    disk.erase("/h2txn");
    assert(startup.startGuest().canPlay);
    assert(startup.signIn("invalid").code == Status::AuthRequired);
    assert(kernel.playable());
    assert(startup.signIn("player-credential").canPlay);
    assert(startup.startGuest().code == Status::AuthRequired);
    assert(kernel.playable());
    auth.now = auth.expiry;
    assert(!kernel.playable());
    assert(startup.state() == H2ConsoleSessionState::Locked);
    auth.revokeStatus = Status::IoFail;
    assert(startup.signOut() == Status::IoFail);
    assert(startup.state() == H2ConsoleSessionState::Locked);
    assert(auth.revocations == 1);
    assert(startup.startGuest().canPlay);
    assert(startup.state() == H2ConsoleSessionState::Guest);
    std::string credential = "invalid";
    assert(startup.submitPlayerCredential(credential).code == Status::AuthRequired);
    assert(credential.empty() && startup.state() == H2ConsoleSessionState::Guest);
    auth.expiry = auth.now + 30;
    credential = "player-credential";
    assert(startup.submitPlayerCredential(credential).canPlay);
    assert(credential.empty() && startup.state() == H2ConsoleSessionState::Player);
    auth.revokeStatus = Status::Ok;
    assert(startup.signOut() == Status::Ok);
    assert(auth.revocations == 2 && startup.state() == H2ConsoleSessionState::Locked);

    constexpr std::string_view email = "player@example.com";
    assert(startup.startGuest().canPlay);
    assert(startup.requestEmailCode(auth, email) == Status::Ok && auth.requests == 1);
    std::string code = "000000";
    assert(startup.submitEmailCode(auth, email, code).code == Status::AuthRequired);
    assert(code.empty() && startup.state() == H2ConsoleSessionState::Guest);
    auth.issuedBearer = "unverified-credential";
    code = "012345";
    assert(startup.submitEmailCode(auth, email, code).code == Status::AuthRequired);
    assert(code.empty() && !session.canAccess(account));
    auth.issuedBearer = "player-credential";
    disk["/h2txn"] = "corrupt";
    code = "012345";
    assert(startup.submitEmailCode(auth, email, code).code == Status::Corrupted);
    assert(code.empty() && !session.canAccess(account));
    assert(startup.state() == H2ConsoleSessionState::Locked);
    disk.erase("/h2txn");
    code = "012345";
    assert(startup.submitEmailCode(auth, email, code).canPlay);
    assert(code.empty() && session.canAccess(account));
    assert(startup.requestEmailCode(auth, email) == Status::AuthRequired && auth.requests == 1);
    code = "012345";
    assert(startup.submitEmailCode(auth, email, code).code == Status::AuthRequired);
    assert(code.empty() && auth.exchanges == 4 && session.canAccess(account));

    H2SignInScreen screen(startup, auth);
    const auto press = [&](size_t index) {
        const TouchPoint point{static_cast<uint16_t>(80 + index % 4 * 160),
                               static_cast<uint16_t>(168 + index / 4 * 80), 0};
        return screen.onTouch({TouchEvent::Kind::Press, point});
    };
    assert(screen.begin(email) == Status::AuthRequired && !screen.active());
    assert(startup.signOut() == Status::Ok);
    assert(startup.startGuest().canPlay);
    assert(screen.begin(email) == Status::Ok && screen.active());
    assert(screen.begin(email) == Status::BadArg);
    assert(!press(0) && screen.digitCount() == 1);
    const auto shortCode = press(11);
    assert(shortCode && shortCode->code == Status::BadArg && auth.exchanges == 4);
    assert(!press(10) && screen.digitCount() == 0);
    for (unsigned i = 0; i < 12; ++i) assert(!press(9));
    assert(screen.digitCount() == 10);
    const auto wrongCode = press(11);
    assert(wrongCode && wrongCode->code == Status::AuthRequired);
    assert(screen.active() && screen.digitCount() == 0 && auth.exchanges == 5);
    assert(!press(0));
    screen.cancel();
    assert(!screen.active() && screen.digitCount() == 0 && !press(11));
    assert(screen.begin(email) == Status::Ok);
    for (const size_t key : {9, 0, 1, 2, 3, 4}) assert(!press(key));
    const auto success = press(11);
    assert(success && success->canPlay && session.canAccess(account));
    assert(!screen.active() && screen.digitCount() == 0 && auth.exchanges == 6);
    std::cout << "H2_SIGN_IN_SCREEN_PASS\n";

    assert(startup.signOut() == Status::Ok);
    SignInSpi spi;
    hal::Gdey075T7DisplayHal display(&spi);
    SignInTouch touch;
    assert(display.init() == DisplayResult::Ok);
    assert(!screen.poll(display, touch).boot && touch.polls == 0);
    assert(screen.begin(email) == Status::Ok);
    touch.next = TouchEvent{TouchEvent::Kind::Press, {240, 328, 0}};
    spi.failPage = true;
    assert(screen.poll(display, touch).display == DisplayResult::HardwareError);
    assert(touch.polls == 0 && display.fullRefreshCounter() == 0);
    spi.failPage = false;
    assert(screen.poll(display, touch).display == DisplayResult::Ok);
    assert(touch.polls == 0 && display.fullRefreshCounter() == 1);
    assert(!screen.poll(display, touch).boot && screen.digitCount() == 1);
    assert(display.fullRefreshCounter() == 2);
    assert(!screen.poll(display, touch).boot && display.fullRefreshCounter() == 2);
    for (const uint16_t index : {0, 1, 2, 3, 4}) {
        touch.next = TouchEvent{TouchEvent::Kind::Press,
                               {static_cast<uint16_t>(80 + index % 4 * 160),
                                static_cast<uint16_t>(168 + index / 4 * 80), 0}};
        assert(!screen.poll(display, touch).boot);
    }
    touch.next = TouchEvent{TouchEvent::Kind::Press, {560, 328, 0}};
    const auto polled = screen.poll(display, touch);
    assert(polled.boot && polled.boot->canPlay && !screen.active());
    assert(display.fullRefreshCounter() == 7);
    std::cout << "H2_SIGN_IN_POLL_PASS\n";

    assert(startup.signOut() == Status::Ok);
    assert(screen.beginEmailEntry() == Status::Ok);
    assert(screen.poll(display, touch).display == DisplayResult::Ok);
    const auto enterEmailKey = [&](uint16_t row, uint16_t col) {
        touch.next = TouchEvent{TouchEvent::Kind::Press,
                               {static_cast<uint16_t>(20 + col * 76),
                                static_cast<uint16_t>(88 + row * 80), 0}};
        return screen.poll(display, touch);
    };
    const auto requestsBefore = auth.requests;
    assert(enterEmailKey(4, 6).codeRequest == Status::BadArg);
    assert(auth.requests == requestsBefore && screen.active());
    assert(!enterEmailKey(1, 0).codeRequest);  // q
    assert(!enterEmailKey(4, 5).codeRequest);  // Back
    constexpr std::string_view keyboard[] = {
        "1234567890", "qwertyuiop", "asdfghjkl@", "zxcvbnm._-"
    };
    for (const char letter : email) {
        uint16_t row = 0;
        while (row < 4 && keyboard[row].find(letter) == std::string_view::npos) ++row;
        assert(row < 4);
        assert(!enterEmailKey(row, keyboard[row].find(letter)).codeRequest);
    }
    const auto requested = enterEmailKey(4, 6);
    assert(requested.codeRequest == Status::Ok && requested.display == DisplayResult::Ok);
    assert(auth.requests == requestsBefore + 1 && screen.active() && screen.digitCount() == 0);
    touch.next = TouchEvent{TouchEvent::Kind::Press, {240, 328, 0}};  // OTP zero
    assert(!screen.poll(display, touch).boot && screen.digitCount() == 1);
    screen.cancel();
    assert(!screen.active() && screen.digitCount() == 0);
    std::cout << "H2_EMAIL_ENTRY_PASS\n";
    // Use a fresh session for the independent lower-level clock and logout cases.
    std::cout << "H2_CONSOLE_STARTUP_GATE_PASS\n";
}

static void testPlayerSessionLifecycle() {
    std::map<std::string, std::string> disk;
    Fake files(disk);
    H2PersistentStorage repo(files);
    TestPlayerAuth auth;
    const auto account = auth.subject;
    H2PlayerSession session(repo, auth);
    H2Kernel kernel(repo, session);

    assert(kernel.boot(account, nullptr, 100).code == Status::AuthRequired);
    assert(session.signIn("device-credential") == Status::AuthRequired);
    assert(session.signIn("player\ncredential") == Status::BadArg);
    assert(session.signIn(std::string(kMaxJwtLen + 1, 'x')) == Status::TooLarge);
    auth.subject = "guest_alice";
    assert(session.signIn("player-credential") == Status::AuthRequired);
    auth.subject = account;
    auth.expiry = auth.now;
    assert(session.signIn("player-credential") == Status::AuthRequired);
    auth.expiry = 130;
    auth.now = 0;
    assert(session.signIn("player-credential") == Status::AuthRequired);
    auth.now = 100;
    assert(session.signIn("player-credential") == Status::Ok);
    assert(kernel.boot(account, nullptr, 100).canPlay);
    assert(!session.canAccess("guest") && !session.isGuestSession());
    assert(session.switchAccount("guest", true, "", 100, false) == Status::AuthRequired);
    assert(session.signIn("player-credential") == Status::AuthRequired);

    auth.now = auth.expiry;
    assert(!kernel.playable());
    --auth.now;
    assert(!session.canAccess(account));
    assert(kernel.logoutUser(true) == Status::Ok);
    assert(auth.revocations == 1);

    auth.now = 131;
    auth.expiry = 160;
    assert(session.signIn("player-credential") == Status::Ok);
    --auth.now;
    assert(!session.canAccess(account));
    auth.now = 132;
    assert(!session.canAccess(account));
    auth.revokeStatus = Status::IoFail;
    assert(kernel.logoutUser(true) == Status::IoFail);
    assert(!session.canAccess(account) && auth.revocations == 2);

    auth.revokeStatus = Status::Ok;
    assert(session.signIn("player-credential") == Status::Ok);
    assert(kernel.boot(account, nullptr, auth.now).canPlay);
    RtcResume rtc;
    assert(kernel.prepareSleep(account, nullptr, auth.now, rtc) == Status::Ok);
    assert(kernel.boot(account, &rtc, auth.now).code == Status::AuthRequired);
    assert(session.signIn("player-credential") == Status::Ok);
    session.invalidatePlayer();
    assert(!session.canAccess(account));

    auth.now = 0;
    assert(kernel.switchUser(account, false, "1234", 0) == Status::AuthRequired);
    assert(kernel.switchUser(account, true, "", 0) == Status::AuthRequired);
    assert(kernel.switchUser("guest", true, "", 0) == Status::Ok);
    assert(kernel.boot("guest", nullptr, 0).canPlay);
    assert(!session.canAccess(account));
    std::cout << "H2_VERIFIED_PLAYER_SESSION_PASS\n";
}

class TestPinMatcher final : public IH2PinMatcher {
public:
    explicit TestPinMatcher(Fake& files) : files_(files) {}
    unsigned calls = 0;
    bool failReset = false;
    Status failure = Status::AuthRequired;

    Status matchPin(const std::string& account, std::string_view pin) override {
        assert(isH2PlayerAccountId(account));
        ++calls;
        if (failReset) files_.fail = 3;
        return pin == "123456" ? Status::Ok : failure;
    }

private:
    Fake& files_;
};

static void testPinRetryDurability() {
    std::map<std::string, std::string> disk;
    Fake files(disk);
    H2PersistentStorage repo(files);
    TestPlayerAuth auth;
    H2PlayerSession session(repo, auth);
    const auto account = auth.subject;
    const std::string other = "bd387e3d-a470-490b-acd6-83d050f87ca2";
    const auto path = "/h2pin_36_" + account + "_retry";
    const auto otherPath = "/h2pin_36_" + other + "_retry";
    H2PinRetryGuard guard(files, repo);
    TestPinMatcher matcher(files);
    assert(guard.verifyPin(account, "123456", matcher) == Status::NotMounted);
    assert(repo.mount() == Status::Ok);
    assert(guard.verifyPin(account, "123456", matcher) == Status::AuthRequired);
    assert(guard.resetAfterVerifiedSignIn(account, session) == Status::AuthRequired);
    assert(session.signIn("player-credential") == Status::Ok);
    assert(guard.resetAfterVerifiedSignIn(other, session) == Status::AuthRequired);
    assert(guard.resetAfterVerifiedSignIn(account, session) == Status::Ok);
    assert(session.logout(true, false) == Status::Ok);
    assert(guard.verifyPin(account, "hash:123456", matcher) == Status::BadArg);
    assert(guard.verifyPin("../alice", "123456", matcher) == Status::BadArg);

    repo.setOtaFreeze(true);
    assert(guard.verifyPin(account, "123456", matcher) == Status::OtaFreeze);
    repo.setOtaFreeze(false);
    files.cap = 131072;
    assert(guard.verifyPin(account, "123456", matcher) == Status::NoSpace);
    files.cap = 1048576;
    for (int fail = 1; fail <= 3; ++fail) {
        files.fail = fail;
        assert(guard.verifyPin(account, "123456", matcher) == Status::IoFail);
        assert(matcher.calls == 0);
    }
    files.fail = 0;

    disk[otherPath] = disk.at(path);
    assert(guard.verifyPin(other, "123456", matcher) == Status::AccountMismatch);
    disk.erase(otherPath);
    matcher.failure = Status::IoFail;
    assert(guard.verifyPin(account, "000000", matcher) == Status::IoFail);
    assert(matcher.calls == 1);

    Fake rebootFiles(disk);
    H2PersistentStorage rebootRepo(rebootFiles);
    assert(rebootRepo.mount() == Status::Ok);
    H2PinRetryGuard rebootGuard(rebootFiles, rebootRepo);
    TestPinMatcher rebootMatcher(rebootFiles);
    for (unsigned i = 1; i < H2PinRetryGuard::kAttempts; ++i) {
        assert(rebootGuard.verifyPin(account, "000000", rebootMatcher) == Status::AuthRequired);
    }
    assert(rebootMatcher.calls == H2PinRetryGuard::kAttempts - 1);
    assert(rebootGuard.verifyPin(account, "123456", rebootMatcher) == Status::AuthRequired);
    assert(rebootMatcher.calls == H2PinRetryGuard::kAttempts - 1);

    assert(session.signIn("player-credential") == Status::Ok);
    assert(rebootGuard.resetAfterVerifiedSignIn(account, session) == Status::Ok);
    rebootMatcher.failReset = true;
    assert(rebootGuard.verifyPin(account, "123456", rebootMatcher) == Status::IoFail);
    rebootFiles.fail = 0;
    rebootMatcher.failReset = false;
    assert(rebootGuard.verifyPin(account, "123456", rebootMatcher) == Status::Ok);
    disk[path].back() ^= 1;
    assert(rebootGuard.verifyPin(account, "123456", rebootMatcher) == Status::BadCrc);
    assert(rebootGuard.resetAfterVerifiedSignIn(account, session) == Status::Ok);
    disk[otherPath] = "unrelated";
    disk[path + ".stage"] = disk.at(path);

    rebootFiles.failRemovePin = true;
    assert(rebootRepo.runLifecycleOp(account, account, CleanupOp::RemoveAccountFromConsole) == Status::IoFail);
    assert(rebootGuard.verifyPin(account, "123456", rebootMatcher) == Status::IoFail);
    assert(disk.count(path));
    Fake recoveredFiles(disk);
    H2PersistentStorage recovered(recoveredFiles);
    assert(recovered.mount() == Status::Ok);
    assert(!disk.count(path) && !disk.count(path + ".stage") && disk.count(otherPath));
    H2PinRetryGuard recoveredGuard(recoveredFiles, recovered);
    assert(recoveredGuard.verifyPin(account, "123456", rebootMatcher) == Status::AuthRequired);
    std::cout << "H2_PIN_RETRY_DURABILITY_PASS\n";
}

class TestProtectedPinPlatform final : public IH2ProtectedPinPlatform {
public:
    using Record = std::array<uint8_t, kH2ProtectedPinBytes>;
    std::map<std::string, Record> records;
    unsigned derivations = 0;
    unsigned writes = 0;
    unsigned failWrite = 0;
    uint8_t saltCounter = 0;
    Status deriveResult = Status::Ok;
    Status eraseResult = Status::Ok;

    Status read(const std::string& account, Record& record) override {
        const auto it = records.find(account);
        if (it == records.end()) return Status::NotFound;
        record = it->second;
        return Status::Ok;
    }
    Status write(const std::string& account, const Record& record) override {
        if (++writes == failWrite) return Status::IoFail;
        records[account] = record;
        return Status::Ok;
    }
    Status erase(const std::string& account) override {
        if (eraseResult != Status::Ok) return eraseResult;
        records.erase(account);
        return Status::Ok;
    }
    Status randomSalt(uint8_t* salt) override {
        std::fill_n(salt, kH2PinSaltBytes, ++saltCounter);
        return Status::Ok;
    }
    Status derivePin(std::string_view pin, const uint8_t* salt, uint8_t* digest) override {
        ++derivations;
        if (deriveResult != Status::Ok) return deriveResult;
        for (size_t i = 0; i < kH2PinDigestBytes; ++i) {
            digest[i] = salt[i % kH2PinSaltBytes] ^ static_cast<uint8_t>(pin[i % pin.size()]);
        }
        return Status::Ok;
    }
};

static void testProtectedPinLifecycle() {
    std::map<std::string, std::string> disk;
    Fake files(disk);
    H2PersistentStorage repo(files);
    TestPlayerAuth auth;
    H2PlayerSession session(repo, auth);
    TestProtectedPinPlatform platform;
    H2ProtectedPin pin(repo, platform);
    H2Kernel kernel(repo, session);
    H2ConsoleStartup startup(kernel, session);
    const auto account = auth.subject;
    const std::string other = "bd387e3d-a470-490b-acd6-83d050f87ca2";

    assert(pin.verify(account, "123456") == Status::NotMounted);
    assert(repo.mount() == Status::Ok);
    assert(pin.enroll(account, "123456", session) == Status::AuthRequired);
    std::string input = "123456";
    assert(startup.enrollPin(&pin, input) == Status::AuthRequired && input.empty());
    assert(session.signIn("player-credential") == Status::Ok);
    input = "123456";
    assert(startup.enrollPin(&pin, input) == Status::AuthRequired && input.empty());
    assert(kernel.boot(account, nullptr, 100).canPlay);
    input = "123456";
    assert(startup.enrollPin(nullptr, input) == Status::NotMounted && input.empty());
    input = "123456";
    assert(startup.enrollPin(&pin, input) == Status::Ok && input.empty());
    repo.setOtaFreeze(true);
    assert(startup.removePin(&pin) == Status::OtaFreeze);
    repo.setOtaFreeze(false);
    assert(startup.removePin(&pin) == Status::Ok);
    assert(pin.enroll(other, "123456", session) == Status::AuthRequired);
    assert(pin.enroll(account, "not-a-pin", session) == Status::BadArg);
    assert(pin.enroll(account, "123456", session) == Status::Ok);
    const auto original = platform.records.at(account);
    assert(pin.enroll(account, "123456", session) == Status::Ok);
    assert(platform.records.at(account) != original);

    platform.records[other] = platform.records.at(account);
    assert(pin.verify(other, "123456") == Status::AccountMismatch);
    assert(pin.erase(other, session) == Status::AuthRequired);
    assert(pin.verify(account, "123456") == Status::Ok);
    auto calls = platform.derivations;
    platform.failWrite = platform.writes + 1;
    assert(pin.verify(account, "123456") == Status::IoFail);
    assert(platform.derivations == calls);

    platform.failWrite = platform.writes + 2;
    assert(pin.verify(account, "123456") == Status::IoFail);
    ++calls;
    assert(platform.derivations == calls);
    platform.failWrite = 0;
    platform.deriveResult = Status::IoFail;
    assert(pin.verify(account, "000000") == Status::IoFail);
    ++calls;
    assert(platform.derivations == calls);
    platform.deriveResult = Status::Ok;
    assert(session.logout(true, false) == Status::Ok);

    H2ProtectedPin rebooted(repo, platform);
    for (unsigned i = 2; i < H2PinRetryGuard::kAttempts; ++i) {
        assert(rebooted.verify(account, "000000") == Status::AuthRequired);
        ++calls;
    }
    assert(rebooted.verify(account, "123456") == Status::AuthRequired);
    assert(platform.derivations == calls);

    assert(session.signIn("player-credential") == Status::Ok);
    assert(rebooted.enroll(account, "654321", session) == Status::Ok);
    assert(rebooted.verify(account, "123456") == Status::AuthRequired);
    assert(rebooted.verify(account, "654321") == Status::Ok);
    repo.setOtaFreeze(true);
    assert(rebooted.erase(account, session) == Status::OtaFreeze);
    repo.setOtaFreeze(false);
    assert(rebooted.erase(account, session) == Status::Ok);
    assert(rebooted.verify(account, "654321") == Status::AuthRequired);
    assert(platform.records.count(other));

    H2PersistentStorage securedRepo(files, &platform);
    assert(securedRepo.mount() == Status::Ok);
    H2ProtectedPin securedPin(securedRepo, platform);
    assert(securedPin.enroll(account, "654321", session) == Status::Ok);
    OutboxItem pending;
    pending.ownerAccountId = account;
    pending.matchId = "encrypted";
    pending.actionId = "queued";
    assert(securedRepo.enqueueOutbox(account, pending) == Status::Ok);
    assert(securedRepo.runLifecycleOp(account, account, CleanupOp::RemoveAccountFromConsole) ==
           Status::AuthRequired);
    assert(platform.records.count(account) && !disk.count("/h2cleanup"));
    assert(files.remove("/h2o_0"));

    platform.eraseResult = Status::IoFail;
    assert(securedRepo.runLifecycleOp(account, account, CleanupOp::RemoveAccountFromConsole) ==
           Status::IoFail);
    assert(platform.records.count(account) && disk.at("/h2cleanup").substr(0, 4) == "H2L2");
    H2PersistentStorage missingVault(files);
    assert(missingVault.mount() == Status::IoFail && !missingVault.isMounted());
    platform.eraseResult = Status::Ok;
    H2PersistentStorage recovered(files, &platform);
    assert(recovered.mount() == Status::Ok);
    assert(!platform.records.count(account) && platform.records.count(other));
    assert(!disk.count("/h2cleanup"));
    std::cout << "H2_PROTECTED_PIN_LIFECYCLE_PASS\n";
}

static void testImmutableMoveReplay() {
    std::map<std::string, std::string> disk;
    Fake files(disk);
    H2PersistentStorage repo(files);
    TestSession session;
    H2Kernel kernel(repo, session);
    assert(kernel.boot("alice", nullptr, 1).canPlay);

    const std::string match = "bd387e3d-a470-490b-acd6-83d050f87ca3";
    const std::string different = "bd387e3d-a470-490b-acd6-83d050f87ca4";
    OutboxItem original;
    original.ownerAccountId = "alice";
    original.matchId = match;
    original.actionId = "bd387e3d-a470-490b-acd6-83d050f87ca1";
    original.expectedVersion = 3;
    original.payloadJson = R"({"p_expected_version":3,"p_public_state":{"turn":4},"p_private_state":{"draw":1},"p_next_active_seat":1})";
    auto later = original;
    later.actionId = "bd387e3d-a470-490b-acd6-83d050f87ca2";
    later.expectedVersion = 4;
    later.payloadJson = R"({"p_expected_version":4,"p_public_state":{"turn":5},"p_private_state":{"draw":2},"p_next_active_seat":0})";
    assert(repo.enqueueOutbox("alice", later) == Status::Ok);

    Checkpoint checkpoint;
    checkpoint.ownerAccountId = "alice";
    checkpoint.matchId = match;
    checkpoint.stateVersion = 4;
    checkpoint.activeSeat = 1;
    checkpoint.publicJson = R"({"turn":4})";
    checkpoint.privateJson = R"({"draw":1})";
    assert(kernel.saveMoveAndCheckpoint("alice", checkpoint, &original, 2) == Status::Ok);
    checkpoint.stateVersion = 5;
    checkpoint.activeSeat = 0;
    checkpoint.publicJson = R"({"turn":5})";
    checkpoint.privateJson = R"({"draw":2})";
    assert(kernel.saveMoveAndCheckpoint("alice", checkpoint, nullptr, 3) == Status::Ok);

    Fake reboot(files.disk);
    H2PersistentStorage restarted(reboot);
    H2Kernel recovered(restarted, session);
    assert(recovered.boot("alice", nullptr, 4).canPlay);
    OutboxItem replay;
    assert(recovered.nextPendingMove("bob", match, replay) == Status::AccountMismatch);
    session.unlocked = false;
    assert(recovered.nextPendingMove("alice", match, replay) == Status::AuthRequired);
    session.unlocked = true;
    assert(recovered.nextPendingMove("alice", match, replay) == Status::Ok);
    assert(replay.actionId == original.actionId && replay.expectedVersion == 3);
    assert(replay.payloadJson == original.payloadJson);

    AckInfo ack;
    ack.ownerAccountId = original.ownerAccountId;
    ack.matchId = original.matchId;
    ack.actionId = original.actionId;
    ack.serverVersion = 4;
    ack.activeSeat = 1;
    ack.accepted = true;
    Checkpoint acknowledged;
    assert(recovered.applyServerAck("alice", ack, acknowledged) == Status::Ok);
    assert(acknowledged.stateVersion == 5 && acknowledged.activeSeat == 0);
    assert(recovered.nextPendingMove("alice", match, replay) == Status::Ok);
    assert(replay.actionId == later.actionId && replay.payloadJson == later.payloadJson);
    assert(restarted.markOutboxState("alice", later.actionId, OutboxState::StaleConflict, 40001) ==
           Status::Ok);
    assert(recovered.nextPendingMove("alice", match, replay) == Status::BadVersion);

    auto nonMove = later;
    nonMove.matchId = different;
    nonMove.actionId = "bd387e3d-a470-490b-acd6-83d050f87ca5";
    nonMove.actionType = 2;
    assert(restarted.enqueueOutbox("alice", nonMove) == Status::Ok);
    assert(recovered.nextPendingMove("alice", different, replay) == Status::BadArg);
    auto duplicate = nonMove;
    duplicate.actionId = "bd387e3d-a470-490b-acd6-83d050f87ca6";
    duplicate.actionType = 1;
    assert(restarted.enqueueOutbox("alice", duplicate) == Status::Ok);
    assert(recovered.nextPendingMove("alice", different, replay) == Status::BadVersion);
    std::cout << "H2_IMMUTABLE_MOVE_REPLAY_PASS\n";
}

class TestSdBackend final : public IH2SdBackend {
public:
    std::map<std::string, std::string> files;
    bool present = false;
    bool tear = false;
    bool corruptAppend = false;
    bool ejectOnRead = false;
    bool failPublish = false;
    bool ejectAfterPublish = false;
    Status mount() override { return present ? Status::Ok : Status::NoMedia; }
    Status size(const std::string& path, uint32_t& bytes) override {
        if (!present) return Status::NoMedia;
        const auto found = files.find(path);
        if (found == files.end()) return Status::NotFound;
        bytes = found->second.size();
        return Status::Ok;
    }
    Status read(const std::string& path, uint32_t offset, uint8_t* data, size_t length) override {
        if (ejectOnRead) {
            present = false;
            ejectOnRead = false;
        }
        uint32_t bytes = 0;
        const auto status = size(path, bytes);
        if (status != Status::Ok) return status;
        if (offset > bytes || length > bytes - offset) return Status::BadArg;
        std::memcpy(data, files.at(path).data() + offset, length);
        return Status::Ok;
    }
    Status append(const std::string& path, const uint8_t* data, size_t length) override {
        if (!present) return Status::NoMedia;
        files[path].append(reinterpret_cast<const char*>(data), tear ? length / 2 : length);
        if (corruptAppend) files[path].back() ^= 1;
        if (!tear) return Status::Ok;
        present = false;
        return Status::IoFail;
    }
    Status remove(const std::string& path) override {
        if (!present) return Status::NoMedia;
        return files.erase(path) ? Status::Ok : Status::NotFound;
    }
    Status makeDirectory(const std::string&) override { return present ? Status::Ok : Status::NoMedia; }
    Status publishNew(const std::string& stage, const std::string& path) override {
        if (!present) return Status::NoMedia;
        if (failPublish) return Status::IoFail;
        if (!files.count(stage) || files.count(path)) return Status::BadArg;
        files[path] = files.at(stage);
        files.erase(stage);
        if (ejectAfterPublish) present = false;
        return Status::Ok;
    }
};

static void testSdIsolationAndRecovery() {
    std::map<std::string, std::string> disk;
    Fake littlefs(disk);
    TestSdBackend card;
    core::ResourceCoordinator bus;
    H2SdFiles sd(card, bus, 1);
    H2PersistentStorage repo(littlefs, nullptr, &sd);
    TestSession session;
    H2Kernel kernel(repo, session);
    assert(sd.mount() == Status::NoMedia);
    assert(kernel.boot("alice", nullptr, 1).canPlay);
    Checkpoint checkpoint;
    checkpoint.ownerAccountId = "alice";
    checkpoint.matchId = "match";
    checkpoint.publicJson = "{}";
    OutboxItem move;
    move.ownerAccountId = "alice";
    move.matchId = "match";
    move.actionId = "action";
    move.payloadJson = "{}";
    assert(kernel.saveMoveAndCheckpoint("alice", checkpoint, &move, 1) == Status::Ok);
    const auto critical = disk;

    const uint8_t data[] = {'g', 'a', 'm', 'e', 'd', 'a', 't', 'a'};
    const uint32_t crc = computeCrc32(data, sizeof(data));
    assert(kernel.writeSdExportSlice("alice", "archive.bin", data, 4, 0) == Status::NoMedia);
    card.present = true;
    assert(sd.mount() == Status::Ok);
    assert(kernel.writeSdExportSlice("bob", "archive.bin", data, 4, 0) == Status::AccountMismatch);
    assert(kernel.writeSdExportSlice("alice", "../archive.bin", data, 4, 0) == Status::PathTraversal);
    assert(kernel.writeSdExportSlice("alice", "archive.part", data, 4, 0) == Status::PathTraversal);
    assert(kernel.writeSdExportSlice("alice", "ARCHIVE.BIN", data, 4, 0) == Status::PathTraversal);
    assert(kernel.writeSdExportSlice("alice", "archive.bin", data, 4, UINT64_MAX) == Status::TooLarge);
    {
        core::ScopedResourceGuard display(bus, 1, ResourceId::DisplaySpi);
        assert(display.ok());
        assert(kernel.writeSdExportSlice("alice", "archive.bin", data, 4, 0) == Status::IoFail);
    }
    repo.setOtaFreeze(true);
    assert(kernel.writeSdExportSlice("alice", "archive.bin", data, 4, 0) == Status::OtaFreeze);
    repo.setOtaFreeze(false);
    assert(kernel.writeSdExportSlice("alice", "archive.bin", data, 4, 0) == Status::Ok);
    card.tear = true;
    assert(kernel.writeSdExportSlice("alice", "archive.bin", data + 4, 4, 4) == Status::IoFail);
    assert(kernel.finishSdExport("alice", "archive.bin", 8, crc) == Status::NoMedia);
    assert(disk == critical);
    Checkpoint found;
    assert(kernel.loadMatch("alice", "match", found) == Status::Ok);
    std::vector<OutboxItem> queued;
    assert(repo.listOutbox("alice", queued) == Status::Ok && queued.size() == 1);

    card.present = true;
    card.tear = false;
    assert(sd.mount() == Status::Ok);
    assert(kernel.writeSdExportSlice("alice", "archive.bin", data + 4, 4, 4) == Status::BadVersion);
    assert(kernel.finishSdExport("alice", "archive.bin", 8, crc) == Status::BadVersion);
    assert(kernel.writeSdExportSlice("alice", "archive.bin", data, 8, 0) == Status::Ok);
    assert(kernel.finishSdExport("alice", "archive.bin", 8, crc ^ 1) == Status::BadCrc);
    card.failPublish = true;
    assert(kernel.finishSdExport("alice", "archive.bin", 8, crc) == Status::IoFail);
    assert(card.files.count("/amuslate/exports/alice/archive.bin.part") == 1);
    card.failPublish = false;
    H2PersistentStorage restarted(littlefs, nullptr, &sd);
    H2Kernel restored(restarted, session);
    assert(restored.boot("alice", nullptr, 2).canPlay);
    auto recoveredCritical = critical;
    recoveredCritical.erase("/h2txn_c");
    recoveredCritical.erase("/h2txn_o");
    assert(disk == recoveredCritical);
    assert(restored.finishSdExport("alice", "archive.bin", 8, crc) == Status::Ok);
    assert(restored.finishSdExport("alice", "archive.bin", 8, crc) == Status::Ok);
    assert(restored.writeSdExportSlice("alice", "archive.bin", data, 8, 0) == Status::BadArg);
    assert(card.files.at("/amuslate/exports/alice/archive.bin") == "gamedata");
    assert(disk == recoveredCritical);

    card.files["/amuslate/content/test.dat"] = "abcdef";
    uint8_t slice[3]{};
    assert(sd.readContent("test.dat", 2, slice, sizeof(slice)) == Status::Ok);
    assert(std::memcmp(slice, "cde", sizeof(slice)) == 0);
    assert(sd.readContent("../test.dat", 0, slice, sizeof(slice)) == Status::PathTraversal);
    std::cout << "H2_SD_ISOLATION_AND_RECOVERY_PASS\n";

    const auto published = card.files.at("/amuslate/exports/alice/archive.bin");
    const std::string retryPath = "/amuslate/exports/alice/retry.bin";
    card.corruptAppend = true;
    assert(restored.writeSdExportSlice("alice", "retry.bin", data, 4, 0) == Status::BadCrc);
    assert(!card.files.count(retryPath));
    card.corruptAppend = false;
    card.ejectOnRead = true;
    assert(restored.writeSdExportSlice("alice", "retry.bin", data, 4, 0) == Status::NoMedia);
    assert(!card.files.count(retryPath) && card.files.at(retryPath + ".part") == "game");
    card.present = true;
    assert(sd.mount() == Status::Ok);
    assert(restored.writeSdExportSlice("alice", "retry.bin", data, 4, 0) == Status::Ok);
    card.ejectOnRead = true;
    assert(restored.writeSdExportSlice("alice", "retry.bin", data + 4, 4, 4) == Status::NoMedia);
    assert(!card.files.count(retryPath) && card.files.at(retryPath + ".part") == "gamedata");
    card.present = true;
    assert(sd.mount() == Status::Ok);
    card.ejectAfterPublish = true;
    assert(restored.finishSdExport("alice", "retry.bin", 8, crc) == Status::NoMedia);
    assert(card.files.at(retryPath) == "gamedata" && !card.files.count(retryPath + ".part"));
    card.present = true;
    assert(sd.mount() == Status::Ok);
    assert(restored.finishSdExport("alice", "retry.bin", 8, crc) == Status::Ok);
    assert(restored.writeSdExportSlice("alice", "retry.bin", data, 4, 0) == Status::BadArg);
    assert(card.files.at("/amuslate/exports/alice/archive.bin") == published && disk == recoveredCritical);
    const std::array<uint8_t, 1025> multiRead{};
    card.corruptAppend = true;
    assert(restored.writeSdExportSlice("alice", "multi.bin", multiRead.data(), multiRead.size(), 0) ==
           Status::BadCrc);
    card.corruptAppend = false;
    card.ejectAfterPublish = false;
    assert(restored.writeSdExportSlice("alice", "multi.bin", multiRead.data(), multiRead.size(), 0) ==
           Status::Ok);
    std::cout << "H2_SD_REINSERTION_AND_READBACK_PASS\n";
}
static void testCompletedCheckpointSlotRecovery() {
    std::map<std::string,std::string> disk;
    Fake files(disk);
    H2PersistentStorage storage(files);
    assert(storage.mount() == Status::Ok);
    Checkpoint active;
    active.ownerAccountId = "alice";
    active.gameSlug = "tic-tac-toe";
    active.topology = static_cast<uint8_t>(GameplayTopology::TurnBasedAsync);
    for (size_t index = 0; index < kMaxConcurrentMatches; ++index) {
        active.matchId = "match" + std::to_string(index);
        assert(storage.saveCheckpoint("alice", active) == Status::Ok);
    }
    auto finished = active;
    finished.lifecycle = static_cast<uint8_t>(MatchLifecycle::Completed);
    finished.turnState = static_cast<uint8_t>(TurnState::Resolved);
    finished.publicJson = "{\"board\":\"XXXOO----\"}";
    assert(storage.saveCheckpoint("alice", finished) == Status::Ok);
    auto ninth = active;
    ninth.matchId = "ninth";
    assert(storage.saveCheckpoint("alice", ninth) == Status::NoSpace);

    finished.ackedCloudVersion = finished.stateVersion;
    assert(storage.saveCheckpoint("alice", finished) == Status::Ok);
    OutboxItem unresolved;
    unresolved.ownerAccountId = "alice";
    unresolved.matchId = finished.matchId;
    unresolved.actionId = "pending";
    unresolved.payloadJson = "fixture";
    assert(storage.enqueueOutbox("alice", unresolved) == Status::Ok);
    assert(storage.saveCheckpoint("alice", ninth) == Status::NoSpace);
    AckInfo ack;
    ack.ownerAccountId = "alice";
    ack.matchId = finished.matchId;
    ack.actionId = unresolved.actionId;
    ack.accepted = true;
    ack.serverVersion = finished.stateVersion;
    assert(storage.applyAck("alice", ack, nullptr) == Status::Ok);

    assert(storage.saveCheckpoint("alice", ninth) == Status::Ok);
    H2PersistentStorage reboot(files);
    assert(reboot.mount() == Status::Ok);
    Checkpoint loaded;
    assert(reboot.loadCheckpoint("alice", finished.matchId, loaded) == Status::Ok);
    assert(loaded.publicJson == finished.publicJson);
    active.ackedCloudVersion = finished.ackedCloudVersion;
    assert(reboot.saveCheckpoint("alice", active) == Status::NoSpace);
    assert(reboot.enqueueOutbox("alice", unresolved) == Status::NoSpace);
    assert(reboot.saveCheckpoint("alice", finished) == Status::Ok);
    std::puts("H2_COMPLETED_CHECKPOINT_SLOT_RECOVERY_PASS");
}

int main(){testCompletedCheckpointSlotRecovery();testCleanupPowerCutMatrix();testAccountCleanupStaging();testSdIsolationAndRecovery();testKernelGates();testVerifiedPlayerSession();testPlayerSessionLifecycle();testPinRetryDurability();testProtectedPinLifecycle();testImmutableMoveReplay();std::map<std::string,std::string> disk;Fake f(disk);H2PersistentStorage r(f);Checkpoint c;c.ownerAccountId="alice";c.matchId="match";c.publicJson="state";assert(r.saveCheckpoint("alice",c)==Status::NotMounted);assert(r.mount()==Status::Ok);assert(r.saveCheckpoint("alice",c)==Status::Ok);OutboxItem x;x.ownerAccountId="alice";x.matchId="match";x.actionId="a";x.payloadJson="move";f.failCommitRemove=true;assert(r.commitAtomic("alice",c,&x)==Status::IoFail);assert(!r.isMounted());Checkpoint got;assert(r.loadCheckpoint("alice","match",got)==Status::IoFail);Fake reboot(disk);H2PersistentStorage next(reboot);assert(next.mount()==Status::Ok);assert(next.loadCheckpoint("alice","match",got)==Status::Ok);std::vector<OutboxItem> v;assert(next.listOutbox("alice",v)==Status::Ok&&v.size()==1);assert(next.listOutbox("bob",v)==Status::Ok&&v.empty());next.setOtaFreeze(true);assert(next.saveCheckpoint("alice",c)==Status::OtaFreeze);next.setOtaFreeze(false);AckInfo ack;ack.ownerAccountId="alice";ack.matchId="match";ack.actionId="a";ack.accepted=true;ack.serverVersion=1;assert(next.applyAck("alice",ack,&got)==Status::Ok);assert(next.saveCheckpoint("alice",c)==Status::BadVersion);c.ackedCloudVersion=1;assert(next.saveCheckpoint("alice",c)==Status::Ok);assert(next.listOutbox("alice",v)==Status::Ok&&v.empty());CloudSyncRecord cloud;cloud.ownerAccountId="alice";cloud.gameId="game";cloud.saveId="save";cloud.localRev=UINT64_MAX;cloud.cloudRev=42;cloud.conflict=true;cloud.hasPrivate=true;assert(next.saveCloudRecord("alice",cloud)==Status::Ok);assert(next.saveCloudRecord("bob",cloud)==Status::AccountMismatch);CloudSyncRecord gotCloud;H2PersistentStorage again(reboot);assert(again.mount()==Status::Ok);assert(again.loadCloudRecord("alice","game","save",gotCloud)==Status::Ok&&gotCloud.localRev==UINT64_MAX&&gotCloud.cloudRev==42&&gotCloud.conflict&&gotCloud.hasPrivate);assert(again.loadCloudRecord("bob","game","save",gotCloud)==Status::NotFound);assert(again.loadCloudRecord("alice","../game","save",gotCloud)==Status::BadArg);reboot.fail=3;cloud.cloudRev=43;assert(again.saveCloudRecord("alice",cloud)==Status::IoFail);reboot.fail=0;assert(again.loadCloudRecord("alice","game","save",gotCloud)==Status::Ok&&gotCloud.cloudRev==42);again.setOtaFreeze(true);assert(again.saveCloudRecord("alice",cloud)==Status::OtaFreeze);again.setOtaFreeze(false);reboot.cap=131072;assert(again.saveCloudRecord("alice",cloud)==Status::NoSpace);reboot.cap=1048576;disk["/h2s_5_alice_4_game_save"].back()^=1;assert(again.loadCloudRecord("alice","game","save",gotCloud)==Status::BadCrc);std::cout<<"H2_DURABLE_CLOUD_METADATA_PASS\n";for(int i=0;i<7;++i){c.matchId="extra"+std::to_string(i);assert(again.saveCheckpoint("alice",c)==Status::Ok);}c.matchId="ninth";assert(again.saveCheckpoint("alice",c)==Status::NoSpace);x.matchId=c.matchId;assert(again.commitAtomic("alice",c,&x)==Status::NoSpace);c.matchId="match";assert(again.saveCheckpoint("alice",c)==Status::Ok);H2PersistentStorage full(reboot);assert(full.mount()==Status::Ok);c.matchId="ninth";assert(full.saveCheckpoint("alice",c)==Status::NoSpace);std::cout<<"H2_PERSISTENT_SLOT_CAP_PASS\n";c.matchId="match.bak";assert(full.saveCheckpoint("alice",c)==Status::BadArg);assert(full.runLifecycleOp("bob","alice",CleanupOp::RemoveAccountFromConsole)==Status::AccountMismatch);c.matchId="match";x.matchId=c.matchId;assert(full.enqueueOutbox("alice",x)==Status::Ok);assert(full.runLifecycleOp("alice","alice",CleanupOp::RemoveAccountFromConsole)==Status::AuthRequired);assert(full.applyAck("alice",ack,nullptr)==Status::Ok);reboot.failCleanup=true;assert(full.runLifecycleOp("alice","alice",CleanupOp::RemoveAccountFromConsole)==Status::IoFail);assert(!full.isMounted());reboot.failCleanup=false;H2PersistentStorage cleaned(reboot);assert(cleaned.mount()==Status::Ok);assert(cleaned.loadCheckpoint("alice","match",got)==Status::NotFound);assert(cleaned.loadCloudRecord("alice","game","save",gotCloud)==Status::NotFound);c.ownerAccountId="bob";assert(cleaned.saveCheckpoint("bob",c)==Status::Ok);assert(cleaned.runLifecycleOp("alice","alice",CleanupOp::RemoveAccountFromConsole)==Status::Ok);assert(cleaned.loadCheckpoint("bob","match",got)==Status::Ok);std::cout<<"H2_DURABLE_CLEANUP_PASS\n";disk["/h2txn"]="bad";H2PersistentStorage broken(reboot);assert(broken.mount()==Status::Corrupted&&!broken.isMounted());std::cout<<"H2_PERSISTENT_INTERFACE_RECOVERY_PASS\n";}
