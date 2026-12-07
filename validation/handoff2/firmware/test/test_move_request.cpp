#include "amuslate/h2_auth_kernel.h"
#include "amuslate/h2_move_request.h"
#include "amuslate/h2_move_sync.h"
#include "amuslate/h2_device_ownership.h"
#include "amuslate/h2_persistent_storage.h"

#include <ArduinoJson.h>
#include <cassert>
#include <iostream>
#include <map>

using namespace amuslate;

namespace {
constexpr const char* account = "bd387e3d-a470-490b-acd6-83d050f87ca1";
constexpr const char* match = "bd387e3d-a470-490b-acd6-83d050f87ca2";
constexpr const char* action = "bd387e3d-a470-490b-acd6-83d050f87ca3";

class Files final : public H2DurableFiles {
public:
    std::map<std::string, std::string> data;
    bool failAckRemoval = false;
    bool mount() override { return true; }
    bool capacity(uint64_t& total, uint64_t& used) override {
        total = 1048576;
        used = 0;
        for (const auto& file : data) used += file.second.size();
        return true;
    }
    bool checkpointSlots(size_t& count) override { count = 0; return true; }
    bool exists(const std::string& path) override { return data.count(path) != 0; }
    bool read(const std::string& path, std::string& out, size_t limit) override {
        const auto it = data.find(path);
        if (it == data.end() || it->second.size() > limit) return false;
        out = it->second;
        return true;
    }
    bool write(const std::string& path, const std::string& bytes) override {
        data[path] = bytes;
        return true;
    }
    bool replace(const std::string& from, const std::string& to) override {
        const auto it = data.find(from);
        if (it == data.end()) return false;
        data[to] = std::move(it->second);
        data.erase(it);
        return true;
    }
    bool remove(const std::string& path) override {
        if (failAckRemoval && path == "/h2o_0") return false;
        data.erase(path);
        return true;
    }
};

class Session final : public IH2KernelSession {
public:
    bool unlocked = false;
    bool canAccess(const std::string& actor) const override { return unlocked && actor == account; }
    bool isGuestSession() const override { return false; }
    Status onWake(uint64_t) override { return Status::Ok; }
    Status onSleep() override { return Status::Ok; }
    Status switchAccount(const std::string&, bool, const std::string&, uint64_t, bool) override {
        return Status::AuthRequired;
    }
    Status logout(bool, bool) override { return Status::Ok; }
};

class PlayerAuth final : public IH2PlayerAuth {
public:
    uint64_t now = 100;
    Status verifyPlayer(std::string_view bearer, H2VerifiedPlayer& player) override {
        if (bearer != "fixture-player") return Status::AuthRequired;
        player = {account, 200};
        return Status::Ok;
    }
    Status revokePlayer(std::string_view) override { return Status::Ok; }
    uint64_t trustedEpochSec() const override { return now; }
};

class MoveTransport final : public IH2MoveTransport {
public:
    int http = -1;
    std::string response;
    std::string expectedBody;
    unsigned calls = 0;

    int submitMove(std::string_view bearer, const std::string& body, std::string& out) override {
        assert(bearer == "fixture-player");
        assert(body == expectedBody);
        ++calls;
        out = response;
        return http;
    }
};

class DeviceFixture final : public IH2DeviceVault, public IH2DeviceOwnershipApi {
public:
    unsigned claimRecoveries = 0;
    H2DeviceBinding record;
    Status writeStatus = Status::Ok;
    Status eraseStatus = Status::Ok;
    Status remoteStatus = Status::Ok;
    Status disableStatus = Status::Ok;
    bool failWriteAfterEnable = false;
    bool loseEnableResponse = false;
    bool remoteTracking = false;
    bool exists = false;
    unsigned calls = 0;
    Status recoverDeviceClaim(std::string_view bearer, std::string_view uid, std::string_view code,
                              H2DeviceBinding& binding) override {
        ++claimRecoveries;
        return claimDevice(bearer, uid, code, binding);
    }
    Status loadDevice(H2DeviceBinding& binding) override {
        if (!exists) return Status::NotFound;
        binding = record;
        return Status::Ok;
    }
    Status saveDevice(const H2DeviceBinding& binding) override {
        if (writeStatus != Status::Ok) return writeStatus;
        record = binding;
        exists = true;
        return Status::Ok;
    }
    Status eraseDevice() override {
        if (writeStatus != Status::Ok) return writeStatus;
        if (eraseStatus != Status::Ok) return eraseStatus;
        record = H2DeviceBinding{};
        exists = false;
        return Status::Ok;
    }
    Status claimDevice(std::string_view bearer, std::string_view uid, std::string_view code,
                       H2DeviceBinding& binding) override {
        assert(bearer == "fixture-player" && uid == "fixture-hardware" && code.size() == 16);
        ++calls;
        binding.device = match;
        binding.deviceToken.fill('a');
        return remoteStatus;
    }
    Status setDeviceTracking(std::string_view bearer, std::string_view device, bool enabled) override {
        assert(bearer == "fixture-player" && device == match);
        if (enabled || writeStatus == Status::Ok) assert(!record.tracking);
        ++calls;
        if (!enabled && disableStatus != Status::Ok) return disableStatus;
        if (remoteStatus == Status::Ok) remoteTracking = enabled;
        if (enabled && failWriteAfterEnable) writeStatus = Status::IoFail;
        if (enabled && loseEnableResponse) return Status::IoFail;
        return remoteStatus;
    }
    Status revokeDeviceCredential(std::string_view bearer, std::string_view device) override {
        assert(bearer == "fixture-player" && device == match);
        ++calls;
        return remoteStatus;
    }
    Status prepareDeviceTransfer(std::string_view bearer, std::string_view device,
                                 std::string_view recipient, std::string_view code) override {
        assert(bearer == "fixture-player" && device == match && recipient == action);
        assert(code == std::string(64, 'a'));
        ++calls;
        return remoteStatus;
    }
};

void testDeviceOwnership() {
    Files files;
    H2PersistentStorage storage(files);
    PlayerAuth auth;
    H2PlayerSession player(storage, auth);
    DeviceFixture fixture;
    H2DeviceOwnership owner(player, fixture, fixture);
    constexpr std::string_view code = "fixture-code-one";
    assert(owner.claim(account, "fixture-hardware", code) == Status::AuthRequired);
    assert(owner.claim("fixture-hardware", code) == Status::AuthRequired);
    assert(owner.setTracking(true) == Status::AuthRequired);
    assert(owner.revoke() == Status::AuthRequired);
    assert(owner.prepareTransfer(action, code) == Status::AuthRequired && fixture.calls == 0);
    assert(owner.finishPendingCleanup() == Status::AuthRequired);
    assert(player.signIn("fixture-player") == Status::Ok);
    assert(owner.claim(account, "fixture-hardware", "short") == Status::BadArg);
    fixture.writeStatus = Status::IoFail;
    assert(owner.claim(account, "fixture-hardware", code) == Status::IoFail);
    assert(!fixture.exists && !owner.mayCollectLocation(true, true));
    fixture.writeStatus = Status::Ok;
    assert(owner.recoverClaim("fixture-hardware", code) == Status::Ok);
    assert(owner.recoverClaim("fixture-hardware", code) == Status::BadArg);
    assert(fixture.claimRecoveries == 1);
    assert(fixture.record.owner == account && !fixture.record.tracking);
    assert(owner.claim(account, "fixture-hardware", code) == Status::BadArg);
    fixture.record.owner = match;
    assert(owner.setTracking(account, true) == Status::AccountMismatch);
    fixture.record.owner = account;
    assert(owner.setTracking(true) == Status::Ok);
    assert(owner.mayCollectLocation(true, true) && !owner.mayCollectLocation(false, true));
    assert(!owner.mayCollectLocation(true, false));
    H2DeviceOwnership rebooted(player, fixture, fixture);
    assert(!rebooted.mayCollectLocation(true, true));
    fixture.failWriteAfterEnable = true;
    const auto beforeRollback = fixture.calls;
    assert(owner.setTracking(true) == Status::IoFail);
    assert(fixture.calls == beforeRollback + 2 && !fixture.remoteTracking);
    assert(!fixture.record.tracking && !owner.mayCollectLocation(true, true));
    fixture.writeStatus = Status::Ok;
    fixture.disableStatus = Status::AuthRequired;
    assert(owner.setTracking(true) == Status::AuthRequired);
    assert(fixture.remoteTracking && !fixture.record.tracking && !owner.mayCollectLocation(true, true));
    fixture.disableStatus = Status::Ok;
    fixture.failWriteAfterEnable = false;
    fixture.writeStatus = Status::Ok;
    assert(owner.setTracking(false) == Status::Ok && !fixture.remoteTracking);
    fixture.loseEnableResponse = true;
    assert(owner.setTracking(true) == Status::IoFail && !fixture.remoteTracking);
    assert(!fixture.record.tracking && !owner.mayCollectLocation(true, true));
    fixture.loseEnableResponse = false;
    const auto calls = fixture.calls;
    fixture.writeStatus = Status::IoFail;
    assert(owner.setTracking(account, false) == Status::IoFail);
    assert(fixture.calls == calls + 1 && !owner.mayCollectLocation(true, true));
    fixture.writeStatus = Status::Ok;
    assert(owner.setTracking(account, true) == Status::Ok);
    fixture.remoteStatus = Status::IoFail;
    assert(owner.setTracking(account, false) == Status::IoFail);
    assert(!owner.mayCollectLocation(true, true) && !fixture.record.tracking);
    assert(owner.setTracking(account, true) == Status::IoFail);
    assert(!owner.mayCollectLocation(true, true));
    assert(owner.revoke(account) == Status::IoFail && fixture.exists);
    fixture.remoteStatus = Status::Ok;
    fixture.writeStatus = Status::IoFail;
    assert(owner.revoke(account) == Status::IoFail && fixture.exists);
    fixture.writeStatus = Status::Ok;
    assert(owner.revoke() == Status::Ok && !fixture.exists);
    assert(owner.claim(account, "fixture-hardware", code) == Status::Ok);
    const std::string transferCode(64, 'a');
    assert(owner.prepareTransfer(account, account, transferCode) == Status::BadArg);
    assert(owner.prepareTransfer(account, action, "short") == Status::BadArg);
    fixture.remoteStatus = Status::IoFail;
    assert(owner.prepareTransfer(account, action, transferCode) == Status::IoFail && fixture.exists);
    fixture.remoteStatus = Status::Ok;
    fixture.writeStatus = Status::IoFail;
    assert(owner.prepareTransfer(account, action, transferCode) == Status::IoFail && fixture.exists);
    fixture.writeStatus = Status::Ok;
    fixture.eraseStatus = Status::IoFail;
    assert(owner.prepareTransfer(action, transferCode) == Status::IoFail && fixture.exists);
    assert(fixture.record.cleanupPending && !fixture.record.tracking);
    assert(fixture.record.deviceToken == (std::array<char, 64>{}));
    const auto transferCalls = fixture.calls;
    fixture.remoteStatus = Status::AuthRequired;
    fixture.eraseStatus = Status::Ok;
    H2DeviceOwnership afterTransfer(player, fixture, fixture);
    fixture.record.owner = match;
    assert(afterTransfer.finishPendingCleanup() == Status::AccountMismatch);
    fixture.record.owner = account;
    assert(afterTransfer.prepareTransfer(action, transferCode) == Status::IoFail);
    assert(afterTransfer.finishPendingCleanup() == Status::Ok && !fixture.exists);
    assert(fixture.calls == transferCalls);
    std::cout << "H2_DEVICE_OWNERSHIP_CONSENT_PASS\n";
}

void testMoveTransport() {
    Files files;
    H2PersistentStorage storage(files);
    PlayerAuth auth;
    H2PlayerSession session(storage, auth);
    H2Kernel kernel(storage, session);
    MoveTransport wire;
    H2MoveSync sync(kernel, session, wire);
    assert(sync.sendNext(account, match) == Status::AuthRequired && wire.calls == 0);
    assert(sync.sendNext(match) == Status::AuthRequired && wire.calls == 0);
    assert(sync.poll(match, 0) == Status::AuthRequired && wire.calls == 0);
    assert(kernel.switchUser("guest", true, "", 99) == Status::Ok);
    assert(kernel.boot("guest", nullptr, 99).canPlay);
    assert(sync.sendNext(match) == Status::AuthRequired && wire.calls == 0);
    assert(kernel.logoutUser() == Status::Ok);
    assert(session.signIn("fixture-player") == Status::Ok);
    assert(sync.sendNext(account, match) == Status::AuthRequired && wire.calls == 0);
    assert(kernel.boot(account, nullptr, 100).canPlay);
    Checkpoint checkpoint;
    checkpoint.ownerAccountId = account;
    checkpoint.matchId = match;
    checkpoint.stateVersion = 8;
    checkpoint.activeSeat = 1;
    checkpoint.publicJson = "{}";
    assert(kernel.queueMultiplayerMove(account, checkpoint, action, 7, 100) == Status::Ok);
    OutboxItem pending;
    assert(kernel.nextPendingMove(account, match, pending) == Status::Ok);
    wire.expectedBody = pending.payloadJson;
    storage.setOtaFreeze(true);
    assert(sync.sendNext(account, match) == Status::OtaFreeze && wire.calls == 0);
    storage.setOtaFreeze(false);
    assert(sync.poll(match, UINT32_MAX - 250) == Status::IoFail);
    assert(kernel.nextPendingMove(account, match, pending) == Status::Ok);
    wire.http = 200;
    const auto ackStart = "{\"match_id\":\"" + std::string(match) + "\",\"action_id\":\"";
    wire.response = ackStart + "wrong\",\"version\":8,\"active_seat\":1}";
    assert(!sync.poll(match, 748) && wire.calls == 1);
    assert(sync.poll(match, 749) == Status::Corrupted);
    assert(kernel.nextPendingMove(account, match, pending) == Status::Ok);
    wire.response = ackStart + action + "\",\"version\":8,\"active_seat\":0}";
    assert(!sync.poll(match, 2748) && wire.calls == 2);
    assert(sync.poll(match, 2749) == Status::BadVersion);
    wire.response = ackStart + action + "\",\"version\":8,\"active_seat\":1}";
    files.failAckRemoval = true;
    assert(sync.sendNext(account, match) == Status::IoFail);
    assert(files.exists("/h2ack") && files.exists("/h2o_0"));
    assert(sync.sendNext(account, match) == Status::IoFail && wire.calls == 4);
    assert(sync.sendNext("different", match) == Status::AuthRequired && wire.calls == 4);
    files.failAckRemoval = false;
    storage.setOtaFreeze(true);
    assert(sync.sendNext(account, match) == Status::OtaFreeze && wire.calls == 4);
    assert(files.exists("/h2ack") && files.exists("/h2o_0"));
    storage.setOtaFreeze(false);
    assert(sync.sendNext(match) == Status::NotFound && wire.calls == 4);
    assert(!files.exists("/h2ack") && !files.exists("/h2o_0"));
    assert(kernel.playable());
    assert(kernel.nextPendingMove(account, match, pending) == Status::NotFound);
    assert(kernel.loadMatch(account, match, checkpoint) == Status::Ok);
    assert(checkpoint.ackedCloudVersion == 8);

    const std::string next = "bd387e3d-a470-490b-acd6-83d050f87ca4";
    checkpoint.stateVersion = 9;
    assert(kernel.queueMultiplayerMove(account, checkpoint, next, 8, 101) == Status::Ok);
    assert(kernel.nextPendingMove(account, match, pending) == Status::Ok);
    wire.expectedBody = pending.payloadJson;
    wire.response = R"({"code":"40001"})";
    wire.http = 400;
    assert(sync.sendNext(account, match) == Status::IoFail);
    assert(kernel.nextPendingMove(account, match, pending) == Status::Ok);
    assert(pending.payloadJson == wire.expectedBody);
    wire.http = 500;
    assert(sync.sendNext(account, match) == Status::BadVersion);
    std::vector<OutboxItem> outbox;
    assert(storage.listOutbox(account, outbox) == Status::Ok && outbox.size() == 1);
    assert(outbox[0].state == OutboxState::StaleConflict && outbox[0].lastError == 40001);
    assert(outbox[0].payloadJson == wire.expectedBody);
    const auto conflictCalls = wire.calls;
    assert(sync.sendNext(account, match) == Status::BadVersion && wire.calls == conflictCalls);

    struct ErrorCase {
        const char* matchId;
        const char* actionId;
        int http;
        int32_t sqlState;
        Status result;
    };
    for (const auto& error : {
             ErrorCase{"bd387e3d-a470-490b-acd6-83d050f87ca5",
                       "bd387e3d-a470-490b-acd6-83d050f87ca6", 403, 42501, Status::AuthRequired},
             ErrorCase{"bd387e3d-a470-490b-acd6-83d050f87ca7",
                       "bd387e3d-a470-490b-acd6-83d050f87ca8", 400, 22023, Status::BadArg}}) {
        checkpoint.matchId = error.matchId;
        checkpoint.stateVersion = 2;
        checkpoint.ackedCloudVersion = 1;
        assert(kernel.queueMultiplayerMove(account, checkpoint, error.actionId, 1, 102) == Status::Ok);
        assert(kernel.nextPendingMove(account, error.matchId, pending) == Status::Ok);
        wire.expectedBody = pending.payloadJson;
        wire.http = 401;
        wire.response.clear();
        assert(sync.sendNext(account, error.matchId) == Status::AuthRequired);
        assert(kernel.nextPendingMove(account, error.matchId, pending) == Status::Ok);
        wire.response = "{\"code\":\"" + std::to_string(error.sqlState) + "\"}";
        wire.http = 401;
        assert(sync.sendNext(account, error.matchId) == Status::AuthRequired);
        wire.http = 429;
        assert(sync.sendNext(account, error.matchId) == Status::IoFail);
        wire.http = error.http == 403 ? 400 : 403;
        assert(sync.sendNext(account, error.matchId) ==
               (wire.http == 403 ? Status::AuthRequired : Status::IoFail));
        assert(kernel.nextPendingMove(account, error.matchId, pending) == Status::Ok);
        assert(pending.payloadJson == wire.expectedBody);
        wire.http = error.http;
        assert(sync.sendNext(account, error.matchId) == error.result);
        assert(storage.listOutbox(account, outbox) == Status::Ok);
        bool found = false;
        for (const auto& item : outbox) {
            if (item.actionId != error.actionId) continue;
            assert(item.state == OutboxState::StaleConflict && item.lastError == error.sqlState);
            assert(item.payloadJson == wire.expectedBody);
            found = true;
        }
        assert(found);
    }
    std::cout << "H2_MOVE_TRANSPORT_RECOVERY_PASS\n";
}
}  // namespace

int main() {
    testDeviceOwnership();
    testMoveTransport();
    Checkpoint checkpoint;
    checkpoint.ownerAccountId = account;
    checkpoint.matchId = match;
    checkpoint.stateVersion = 8;
    checkpoint.ackedCloudVersion = 7;
    checkpoint.activeSeat = 1;
    checkpoint.publicJson = R"({"turn":8})";
    checkpoint.privateJson = R"({"hand":[2,3]})";
    OutboxItem expected;
    assert(makeH2MoveRequest(checkpoint, action, 7, 55, expected) == Status::Ok);
    ArduinoJson::JsonDocument body;
    assert(!deserializeJson(body, expected.payloadJson));
    assert(body.size() == 6 && body["p_match_id"] == match && body["p_action_id"] == action);
    assert(body["p_expected_version"] == 7 && body["p_next_active_seat"] == 1);
    assert(body["p_public_state"]["turn"] == 8 && body["p_private_state"]["hand"][1] == 3);
    assert(makeH2MoveRequest(checkpoint, "bad-id", 7, 55, expected) == Status::BadArg);
    assert(makeH2MoveRequest(checkpoint, action, 8, 55, expected) == Status::BadVersion);
    auto invalid = checkpoint;
    invalid.publicJson = "{}{}";
    assert(makeH2MoveRequest(invalid, action, 7, 55, expected) == Status::BadArg);
    invalid.publicJson = "[]";
    assert(makeH2MoveRequest(invalid, action, 7, 55, expected) == Status::BadArg);
    invalid.publicJson = std::string(kMaxPublicBytes + 1, 'x');
    assert(makeH2MoveRequest(invalid, action, 7, 55, expected) == Status::TooLarge);
    invalid = checkpoint;
    invalid.privateJson.clear();
    OutboxItem publicOnly;
    assert(makeH2MoveRequest(invalid, action, 7, 55, publicOnly) == Status::Ok);
    assert(!deserializeJson(body, publicOnly.payloadJson) && body["p_private_state"].isNull());
    auto large = checkpoint;
    const std::string publicText(kMaxPublicBytes - std::string_view(R"({"large":""})").size(), 'p');
    const std::string privateText(kMaxPrivateBytes - std::string_view(R"({"secret":""})").size(), 's');
    large.publicJson = "{\"large\":\"" + publicText + "\"}";
    large.privateJson = "{\"secret\":\"" + privateText + "\"}";
    OutboxItem largeMove;
    assert(makeH2MoveRequest(large, action, 7, 55, largeMove) == Status::Ok);
    assert(!deserializeJson(body, largeMove.payloadJson));
    assert(body["p_public_state"]["large"].as<std::string>() == publicText);
    assert(body["p_private_state"]["secret"].as<std::string>() == privateText);
    assert(largeMove.payloadJson.find("{\"large\":\"") != std::string::npos);
    assert(largeMove.payloadJson.size() < kMaxOutboxBytes);
    auto parserLimited = large;
    parserLimited.publicJson = "{\"dense\":[0";
    for (size_t i = 0; i < 3500; ++i) parserLimited.publicJson += ",0";
    parserLimited.publicJson += "]}";
    const auto previousBody = largeMove.payloadJson;
    assert(makeH2MoveRequest(parserLimited, action, 7, 55, largeMove) == Status::TooLarge);
    assert(largeMove.payloadJson == previousBody);
    large.publicJson.back() = ']';
    assert(makeH2MoveRequest(large, action, 7, 55, largeMove) == Status::BadArg);
    assert(largeMove.payloadJson == previousBody);
    std::cout << "H2_LARGE_MOVE_REQUEST_PASS\n";

    Files files;
    H2PersistentStorage repo(files);
    Session session;
    H2Kernel kernel(repo, session);
    assert(kernel.queueMultiplayerMove(account, checkpoint, action, 7, 55) == Status::AuthRequired);
    assert(files.data.empty());
    session.unlocked = true;
    assert(kernel.boot(account, nullptr, 55).canPlay);
    assert(kernel.queueMultiplayerMove(account, checkpoint, action, 7, 55) == Status::Ok);
    auto changed = checkpoint;
    changed.privateJson = R"({"hand":[99]})";
    assert(kernel.queueMultiplayerMove(account, changed, action, 7, 55) == Status::BadArg);
    changed.stateVersion = 9;
    changed.publicJson = R"({"turn":9})";
    assert(kernel.saveMoveAndCheckpoint(account, changed, nullptr, 56) == Status::Ok);
    H2PersistentStorage restarted(files);
    H2Kernel recovered(restarted, session);
    assert(recovered.boot(account, nullptr, 57).canPlay);
    OutboxItem found;
    assert(recovered.nextPendingMove(account, match, found) == Status::Ok);
    assert(found.payloadJson == expected.payloadJson && found.actionId == action);
    std::cout << "H2_MULTIPLAYER_REQUEST_DURABILITY_PASS\n";
}
