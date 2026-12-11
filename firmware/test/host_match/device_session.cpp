// A single host process stands in for a powered-on console. Pairing secrets stay in RAM.
#include "device_pairing_client.h"
#include "HTTPClient.h"
#include <ArduinoJson.h>
#include <iostream>
#include <string>

namespace {
class MemoryStore : public DevicePairingStore {
    DevicePairingRecord saved;
    bool present = false;
public:
    ReadResult read(DevicePairingRecord& out) override {
        if (!present) return ReadResult::Empty;
        out = saved;
        return ReadResult::Loaded;
    }
    bool write(const DevicePairingRecord& record) override {
        saved = record;
        present = true;
        return true;
    }
    bool clear() override {
        saved = {};
        present = false;
        return true;
    }
};
}

int runDeviceSession(bool& loseResponse, const char* ca) {
    MemoryStore store;
    DevicePairingClient device(testOrigin, "fixture", ca, store);
    std::string line;
    while (std::getline(std::cin, line)) {
        JsonDocument input, output;
        if (deserializeJson(input, line)) return 1;
        const auto op = input["operation"].as<std::string>();
        loseResponse = input["loseResponse"] | false;
        if (op == "begin" || op == "retryBegin" || op == "poll") {
            const auto result = op == "begin"
                ? device.begin(input["uid"], input["setupKey"])
                : op == "retryBegin" ? device.retryBegin() : device.poll();
            output["retry"] = result.status == DevicePairingStatus::Retry;
            output["pending"] = result.status == DevicePairingStatus::Pending;
            output["paired"] = result.status == DevicePairingStatus::Paired;
            output["device"] = result.deviceId;
            if (result.displayCode[0]) output["code"] = result.displayCode;
        } else if (op == "heartbeat") {
            DeviceRecoveryDirectives directives;
            const auto status = device.heartbeat(time(nullptr), 75, directives);
            output["accepted"] = status == DeviceHeartbeatStatus::Accepted;
            output["denied"] = status == DeviceHeartbeatStatus::AccessDenied;
            output["scanAuthorized"] = directives.scanAuthorized;
            output["version"] = directives.locationRequestVersion;
        } else return 2;
        serializeJson(output, std::cout);
        std::cout << std::endl;
    }
    return 0;
}
