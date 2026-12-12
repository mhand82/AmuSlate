#if defined(ARDUINO_ARCH_ESP32) && defined(AMUSLATE_H2_MEMORY_BENCH)
#include <Arduino.h>
#include <WiFi.h>

#include "amuslate/h2_console_startup.h"
#include "amuslate/h2_esp32_pin_store.h"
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
constexpr const char* checkpointTearFixture = "amuslate-littlefs-checkpoint-tear-v1";
constexpr size_t tornRecordBytes = 256;
const std::string checkpointStage = "/h2c_" + std::to_string(account.size()) +
                                    "_" + account + "_" + match + ".stage";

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
    bool tearCheckpointWrite = false;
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
        if (tearCheckpointWrite && path == checkpointStage) {
            files_.write(path, data.substr(0, tornRecordBytes));
            return false;
        }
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

bool writeWorkload(BenchFiles& files, int command) {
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
        if (command == 'W') {
            checkpoint.privateJson[privateDocument.size() - 2] = 't';
            files.tearCheckpointWrite = true;
            const auto status = kernel.saveMoveAndCheckpoint(account, checkpoint, nullptr, 101);
            std::string partial;
            if (status != Status::IoFail || !files.read(checkpointStage, partial, tornRecordBytes) ||
                partial.size() != tornRecordBytes) {
                Serial.println("H2BENCH checkpoint interruption mismatch");
                return false;
            }
            return true;
        }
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
    const bool interruptAck = command != 'B';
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

bool recoverWorkload(bool checkpointTear = false) {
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
    if (recovered.stateVersion != (checkpointTear ? 1 : 2) ||
        recovered.ackedCloudVersion != (checkpointTear ? 0 : 2) ||
        recovered.activeSeat != (checkpointTear ? 0 : 1) ||
        recovered.publicJson.size() != kMaxPublicBytes ||
        recovered.privateJson.size() != kMaxPrivateBytes ||
        recovered.privateJson[privateDocument.size() - 2] != 's') {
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
    if (!writeWorkload(files, command)) return;
    if (command == 'P' || command == 'W') {
        const auto* fixture = command == 'W' ? checkpointTearFixture : powerCycleFixture;
        if (!passed("power_cycle_fixture",
                    durableReplace(files, powerCycleMarker, fixture, 64)
                        ? Status::Ok : Status::IoFail)) return;
        Serial.println(command == 'W' ? "H2BENCH_CHECKPOINT_TEAR_READY" : "H2BENCH_POWER_CYCLE_READY");
        Serial.flush();
        return;
    }
    LittleFS.end();
    if (!recoverWorkload()) return;
    if (command == 'A') Serial.println("H2BENCH_ACK_INTERRUPTION_PASS");
    Serial.println("H2BENCH_LITTLEFS_WORKLOAD_PASS");
}

void resumePowerCycle(bool checkpointTear) {
    H2LittleFsFiles files;
    if (!passed("power_cycle_mount", files.mount() ? Status::Ok : Status::IoFail)) return;
    if (checkpointTear) {
        std::string partial;
        if (!files.verify(powerCycleMarker, checkpointTearFixture, 64) ||
            files.exists("/h2ack") || files.exists("/h2txn") || files.exists("/h2cleanup") ||
            !files.read(checkpointStage, partial, tornRecordBytes) || partial.size() != tornRecordBytes) {
            Serial.println("H2BENCH refused: no matching checkpoint tear fixture");
            return;
        }
    } else {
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
    if (!recoverWorkload(checkpointTear)) return;
    if (checkpointTear && !passed("checkpoint_stage_cleanup",
                                  files.remove(checkpointStage) ? Status::Ok : Status::IoFail)) return;
    if (!passed("power_cycle_cleanup", files.remove(powerCycleMarker) ? Status::Ok : Status::IoFail)) return;
    Serial.println(checkpointTear ? "H2BENCH_CHECKPOINT_TEAR_RECOVERY_PASS" : "H2BENCH_POWER_CYCLE_RECOVERY_PASS");
}

void runPinBench() {
    H2Esp32PinStore platform;
    if (!passed("pin_secure_store", platform.begin())) return;
    std::array<uint8_t, kH2ProtectedPinBytes> existing{};
    const auto existingStatus = platform.read(account, existing);
    volatile uint8_t* bytes = existing.data();
    for (size_t i = 0; i < existing.size(); ++i) bytes[i] = 0;
    if (existingStatus != Status::NotFound) {
        Serial.println("H2BENCH refused: PIN fixture slot must be empty");
        return;
    }
    H2LittleFsFiles files;
    if (!passed("pin_mount", files.mount() ? Status::Ok : Status::IoFail)) return;
    {
        auto root = LittleFS.open("/");
        if (!root || !root.isDirectory() || root.openNextFile()) {
            Serial.println("H2BENCH refused: LittleFS root must be readable and empty");
            return;
        }
    }
    H2PersistentStorage storage(files, &platform);
    BenchAuth auth;
    H2PlayerSession session(storage, auth);
    H2Kernel kernel(storage, session);
    H2ConsoleStartup startup(kernel, session);
    const auto boot = startup.signIn("bench-fixture");
    if (!passed("pin_start", boot.code) || !boot.canPlay) return;

    // The production salt source requires an associated station. Reuse the
    // disposable board's provisioned network without taking credentials as input.
    WiFi.mode(WIFI_STA);
    WiFi.begin();
    const auto waitStarted = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - waitStarted < 15000) delay(100);
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("H2BENCH PIN requires a provisioned Wi-Fi association for entropy");
        return;
    }

    constexpr std::string_view valid = "123456";
    H2ProtectedPin pin(storage, platform);
    std::string input(valid);
    if (!passed("pin_enrollment", startup.enrollPin(&pin, input))) return;
    bool observed = input.empty() && passed("pin_correct", pin.verify(account, valid));
    for (unsigned i = 0; observed && i < H2PinRetryGuard::kAttempts; ++i) {
        observed = pin.verify(account, "000000") == Status::AuthRequired;
    }

    H2Esp32PinStore reopened;
    H2ProtectedPin afterFailure(storage, reopened);
    if (observed) {
        observed = passed("pin_store_reopen", reopened.begin()) &&
                   afterFailure.verify(account, valid) == Status::AuthRequired;
    }
    const auto removed = startup.removePin(&pin);
    if (!observed) Serial.println("H2BENCH PIN retry or verification mismatch");
    if (passed("pin_fixture_remove", removed) && observed) Serial.println("H2BENCH_PIN_WORKLOAD_PASS");
}
}

void setup() {
    Serial.begin(115200);
    Serial.println("H2BENCH B normal, A simulated interruption, P prepare power cycle, R recover after power cycle");
    Serial.println("H2BENCH W prepare interrupted checkpoint, V verify after power cycle");
    Serial.println("H2BENCH K protected PIN workload on a securely provisioned bench board");
}

void loop() {
    static bool attempted = false;
    if (!attempted && Serial.available()) {
        const auto command = Serial.read();
        if (command == 'B' || command == 'A' || command == 'P' || command == 'R' ||
            command == 'W' || command == 'V' || command == 'K') {
            attempted = true;
            if (command == 'R' || command == 'V') resumePowerCycle(command == 'V');
            else if (command == 'K') runPinBench();
            else runBench(command);
        }
    }
    delay(50);
}
#endif
