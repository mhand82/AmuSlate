#if defined(ARDUINO_ARCH_ESP32) && defined(AMUSLATE_H2_MEMORY_BENCH)
#include <Arduino.h>

#include "amuslate/h2_console_startup.h"
#include "amuslate/h2_littlefs_files.h"
#include "amuslate/h2_persistent_storage.h"

namespace {
using namespace amuslate;

const std::string account = "10000000-0000-0000-0000-000000000001";
const std::string match = "10000000-0000-0000-0000-000000000002";
constexpr std::string_view action = "10000000-0000-0000-0000-000000000003";
constexpr std::string_view publicDocument = R"({"state":""})";
constexpr std::string_view privateDocument = R"({"private":""})";
constexpr const char* powerCycleMarker = "/h2bench_power_cycle";
constexpr const char* powerCycleFixture = "amuslate-littlefs-ack-v1";

class BenchAuth final : public IH2PlayerAuth {
public:
    Status verifyPlayer(std::string_view credential, H2VerifiedPlayer& player) override {
        if (credential != "bench-fixture") return Status::AuthRequired;
        player = {account, 200};
        return Status::Ok;
    }
    Status revokePlayer(std::string_view) override { return Status::Ok; }
    uint64_t trustedEpochSec() const override { return 100; }
};

class BenchFiles final : public H2DurableFiles {
public:
    bool blockAckRemoval = false;
    bool mount() override { return files_.mount(); }
    bool capacity(uint64_t& total, uint64_t& used) override { return files_.capacity(total, used); }
    bool checkpointSlots(size_t& count) override { return files_.checkpointSlots(count); }
    bool firstWithPrefix(const std::string& prefix, std::string& path) override {
        return files_.firstWithPrefix(prefix, path);
    }
    bool exists(const std::string& path) override { return files_.exists(path); }
    bool read(const std::string& path, std::string& data, size_t limit) override {
        return files_.read(path, data, limit);
    }
    bool verify(const std::string& path, const std::string& data, size_t limit) override {
        return files_.verify(path, data, limit);
    }
    bool write(const std::string& path, const std::string& data) override {
        return files_.write(path, data);
    }
    bool replace(const std::string& from, const std::string& to) override {
        return files_.replace(from, to);
    }
    bool remove(const std::string& path) override {
        return !(blockAckRemoval && path == "/h2o_0") && files_.remove(path);
    }

private:
    H2LittleFsFiles files_;
};

bool passed(const char* step, Status status) {
    Serial.printf("H2BENCH %s status=%u\n", step, static_cast<unsigned>(status));
    return status == Status::Ok;
}

std::string stateDocument(std::string_view skeleton, size_t count, char fill) {
    std::string state;
    state.reserve(count);
    state.append(skeleton.substr(0, skeleton.size() - 2));
    state.append(count - skeleton.size(), fill);
    state.append(skeleton.substr(skeleton.size() - 2));
    return state;
}

bool writeWorkload(BenchFiles& files, bool interruptAck) {
    H2PersistentStorage storage(files);
    BenchAuth auth;
    H2PlayerSession session(storage, auth);
    H2Kernel kernel(storage, session);
    H2ConsoleStartup startup(kernel, session);
    const auto start = startup.signIn("bench-fixture");
    if (!passed("start", start.code) || !start.canPlay) return false;

    {
        Checkpoint checkpoint;
        checkpoint.ownerAccountId = account;
        checkpoint.matchId = match;
        checkpoint.publicJson = stateDocument(publicDocument, kMaxPublicBytes, 'p');
        checkpoint.privateJson = stateDocument(privateDocument, kMaxPrivateBytes, 's');
        if (!passed("save", kernel.saveMoveAndCheckpoint(account, checkpoint, nullptr, 100))) return false;
        checkpoint.stateVersion = 2;
        checkpoint.activeSeat = 1;
        if (!passed("queue", kernel.queueMultiplayerMove(account, checkpoint, action, 1, 101))) return false;
    }

    AckInfo ack;
    ack.ownerAccountId = account;
    ack.matchId = match;
    ack.actionId = action;
    ack.serverVersion = 2;
    ack.activeSeat = 1;
    ack.accepted = true;
    Checkpoint acknowledged;
    files.blockAckRemoval = interruptAck;
    const auto status = kernel.applyServerAck(account, ack, acknowledged);
    if (interruptAck) {
        if (status != Status::IoFail || kernel.playable() ||
            !files.exists("/h2ack") || !files.exists("/h2o_0")) {
            Serial.println("H2BENCH acknowledgment interruption mismatch");
            return false;
        }
        Serial.println("H2BENCH durable acknowledgment interrupted");
    } else if (!passed("acknowledge", status)) {
        return false;
    }
    return true;
}

bool recoverWorkload() {
    H2LittleFsFiles rebootFiles;
    H2PersistentStorage storage(rebootFiles);
    BenchAuth auth;
    H2PlayerSession session(storage, auth);
    H2Kernel kernel(storage, session);
    H2ConsoleStartup startup(kernel, session);
    const auto restart = startup.signIn("bench-fixture");
    if (!passed("remount", restart.code) || !restart.canPlay) return false;
    if (rebootFiles.exists("/h2ack") || rebootFiles.exists("/h2o_0")) {
        Serial.println("H2BENCH acknowledged files remain after recovery");
        return false;
    }
    Checkpoint recovered;
    if (!passed("reload", kernel.loadMatch(account, match, recovered))) return false;
    if (recovered.stateVersion != 2 || recovered.ackedCloudVersion != 2 ||
        recovered.activeSeat != 1 || recovered.publicJson.size() != kMaxPublicBytes ||
        recovered.privateJson.size() != kMaxPrivateBytes) {
        Serial.println("H2BENCH checkpoint mismatch");
        return false;
    }
    OutboxItem pending;
    if (kernel.nextPendingMove(account, match, pending) != Status::NotFound) {
        Serial.println("H2BENCH outbox mismatch");
        return false;
    }
    return true;
}

void runBench(int command) {
    BenchFiles files;
    if (!passed("mount", files.mount() ? Status::Ok : Status::IoFail)) return;
    {
        auto root = LittleFS.open("/");
        if (!root || !root.isDirectory() || root.openNextFile()) {
            Serial.println("H2BENCH refused: LittleFS root must be readable and empty");
            return;
        }
    }
    if (!writeWorkload(files, command != 'B')) return;
    if (command == 'P') {
        if (!passed("power_cycle_fixture",
                    durableReplace(files, powerCycleMarker, powerCycleFixture, 64)
                        ? Status::Ok : Status::IoFail)) return;
        Serial.println("H2BENCH_POWER_CYCLE_READY");
        Serial.flush();
        return;
    }
    LittleFS.end();
    if (!recoverWorkload()) return;
    if (command == 'A') Serial.println("H2BENCH_ACK_INTERRUPTION_PASS");
    Serial.println("H2BENCH_LITTLEFS_WORKLOAD_PASS");
}

void resumePowerCycle() {
    H2LittleFsFiles files;
    if (!passed("power_cycle_mount", files.mount() ? Status::Ok : Status::IoFail)) return;
    {
        std::string staged;
        Checkpoint checkpoint;
        if (!files.verify(powerCycleMarker, powerCycleFixture, 64) ||
            !files.exists("/h2ack") || files.exists("/h2txn") || files.exists("/h2cleanup") ||
            !files.read("/h2ack_c", staged, 24800) ||
            decodeH2RecordMetadata(staged, checkpoint) != Status::Ok ||
            checkpoint.ownerAccountId != account || checkpoint.matchId != match ||
            checkpoint.ackedCloudVersion != 2) {
            Serial.println("H2BENCH refused: no matching power-cycle fixture");
            return;
        }
    }
    if (!recoverWorkload()) return;
    if (!passed("power_cycle_cleanup", files.remove(powerCycleMarker) ? Status::Ok : Status::IoFail)) return;
    Serial.println("H2BENCH_POWER_CYCLE_RECOVERY_PASS");
}
}

void setup() {
    Serial.begin(115200);
    Serial.println("H2BENCH B normal, A simulated interruption, P prepare power cycle, R recover after power cycle");
}

void loop() {
    static bool attempted = false;
    if (!attempted && Serial.available()) {
        const auto command = Serial.read();
        if (command == 'B' || command == 'A' || command == 'P' || command == 'R') {
            attempted = true;
            if (command == 'R') resumePowerCycle();
            else runBench(command);
        }
    }
    delay(50);
}
#endif
