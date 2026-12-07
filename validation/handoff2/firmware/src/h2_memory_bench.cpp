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

void runBench() {
    H2LittleFsFiles files;
    if (!passed("mount", files.mount() ? Status::Ok : Status::IoFail)) return;
    {
        auto root = LittleFS.open("/");
        if (!root || !root.isDirectory() || root.openNextFile()) {
            Serial.println("H2BENCH refused: LittleFS root must be readable and empty");
            return;
        }
    }
    H2PersistentStorage storage(files);
    BenchAuth auth;
    H2PlayerSession session(storage, auth);
    H2Kernel kernel(storage, session);
    H2ConsoleStartup startup(kernel, session);
    const auto start = startup.signIn("bench-fixture");
    if (!passed("start", start.code) || !start.canPlay) return;

    {
        Checkpoint checkpoint;
        checkpoint.ownerAccountId = account;
        checkpoint.matchId = match;
        checkpoint.publicJson = stateDocument(publicDocument, kMaxPublicBytes, 'p');
        checkpoint.privateJson = stateDocument(privateDocument, kMaxPrivateBytes, 's');
        if (!passed("save", kernel.saveMoveAndCheckpoint(account, checkpoint, nullptr, 100))) return;
        checkpoint.stateVersion = 2;
        checkpoint.activeSeat = 1;
        if (!passed("queue", kernel.queueMultiplayerMove(account, checkpoint, action, 1, 101))) return;
    }

    AckInfo ack;
    ack.ownerAccountId = account;
    ack.matchId = match;
    ack.actionId = action;
    ack.serverVersion = 2;
    ack.activeSeat = 1;
    ack.accepted = true;
    {
        Checkpoint acknowledged;
        if (!passed("acknowledge", kernel.applyServerAck(account, ack, acknowledged))) return;
    }
    if (!passed("sign_out", startup.signOut())) return;
    LittleFS.end();

    const auto restart = startup.signIn("bench-fixture");
    if (!passed("remount", restart.code) || !restart.canPlay) return;
    Checkpoint recovered;
    if (!passed("reload", kernel.loadMatch(account, match, recovered))) return;
    if (recovered.stateVersion != 2 || recovered.ackedCloudVersion != 2 ||
        recovered.activeSeat != 1 || recovered.publicJson.size() != kMaxPublicBytes ||
        recovered.privateJson.size() != kMaxPrivateBytes) {
        Serial.println("H2BENCH checkpoint mismatch");
        return;
    }
    OutboxItem pending;
    if (kernel.nextPendingMove(account, match, pending) != Status::NotFound) {
        Serial.println("H2BENCH outbox mismatch");
        return;
    }
    Serial.println("H2BENCH_LITTLEFS_WORKLOAD_PASS");
}
}

void setup() {
    Serial.begin(115200);
    Serial.println("H2BENCH send B to run once on empty LittleFS");
}

void loop() {
    static bool attempted = false;
    if (!attempted && Serial.available() && Serial.read() == 'B') {
        attempted = true;
        runBench();
    }
    delay(50);
}
#endif
