#include "device_pairing_client.h"
#include "online_identifiers.h"
#include "supabase_https.h"
#include "provisioning_input.h"
#include <WiFi.h>
#include <cassert>
#include <cstdio>
#include <regex>
#include <string>
#include <vector>

TestWiFi WiFi;

namespace {
constexpr const char* ORIGIN = "https://project.example";
constexpr const char* HARDWARE = "ESP32-TEST-01";
constexpr const char* DEVICE = "00000000-0000-4000-8000-000000000001";
constexpr const char* ATTEMPT = "00000000-0000-4000-8000-000000000002";
constexpr const char* WRONG_ATTEMPT = "00000000-0000-4000-8000-000000000003";

class MemoryStore final : public DevicePairingStore {
public:
    DevicePairingRecord saved;
    bool present = false;
    bool rejectWrites = false;

    ReadResult read(DevicePairingRecord& record) override {
        if (!present) return ReadResult::Empty;
        record = saved;
        return ReadResult::Loaded;
    }

    bool write(const DevicePairingRecord& record) override {
        if (rejectWrites) return false;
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

std::vector<std::string> requests;
MemoryStore* currentStore = nullptr;
bool disconnect = false;
bool wrongAttempt = false;
bool wrongDevice = false;
bool consent = false;
bool lost = true;
bool malformedDirectives = false;
int statusCode = 200;
const char* serverState = "pending";

JsonDocument readRequest(size_t position) {
    JsonDocument packet;
    assert(!deserializeJson(packet, requests.at(position)));
    return packet;
}
} // namespace

// Deterministic replacements for the ESP32 RNG/platform hash. The test drives
// the production state machine and ArduinoJson request encoding.
namespace AmuslateIdentifiers {
bool isUuid(const char* value) {
    return value && std::regex_match(value, std::regex("[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}"));
}
bool isLowerHex(const char* value, size_t digits) {
    return value && strnlen(value, digits + 1) == digits &&
           std::regex_match(value, std::regex("[0-9a-f]+"));
}
void createUuid(char (&value)[37]) {
    strlcpy(value, ATTEMPT, sizeof(value));
}
void randomHex(char* destination, size_t bytes) {
    static char next = '1';
    memset(destination, next++, bytes * 2);
    destination[bytes * 2] = '\0';
}
bool sha256Hex(const char* value, char (&digest)[65]) {
    assert(value);
    const auto hash = std::hash<std::string>{}(value);
    char hex[17];
    snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(hash));
    snprintf(digest, sizeof(digest), "%s%s%s%s", hex, hex, hex, hex);
    return true;
}
} // namespace AmuslateIdentifiers

namespace AmuslateHttps {
Outcome postJson(const char* origin, const char* path, const char*, const char*, const char* humanBearer,
                 const JsonDocument& request, int& httpStatus, JsonDocument& payload, const char* checkinToken) {
    assert(strcmp(origin, ORIGIN) == 0 && !humanBearer && currentStore && currentStore->present);
    std::string wire;
    serializeJson(request, wire);
    requests.push_back(wire);
    httpStatus = statusCode;
    if (disconnect) return Outcome::Unavailable;
    if (strcmp(path, "/functions/v1/device-check-in") == 0) {
        assert(currentStore->saved.phase == DevicePairingPhase::Paired && checkinToken);
        assert(strcmp(checkinToken, currentStore->saved.checkinToken) == 0);
        assert(!request["wifi_aps"].is<JsonArrayConst>() && request["nearby_units"].isNull());
        assert(request["observed_at"].is<const char*>() && strcmp(request["device_id"], DEVICE) == 0);
        assert(wire.find(checkinToken) == std::string::npos);
        payload["accepted"] = true;
        payload["directives"]["location_tracking_enabled"] = consent;
        payload["directives"]["is_lost"] = lost;
        payload["directives"]["request_location_next_wake"] = false;
        if (!malformedDirectives) payload["directives"]["location_request_version"] = 19;
        return Outcome::Response;
    }
    assert(!checkinToken && strcmp(path, "/functions/v1/device-pairing") == 0);
    assert(currentStore->saved.phase == DevicePairingPhase::Pending);
    payload["device_id"] = wrongDevice ? WRONG_ATTEMPT : DEVICE;
    payload["attempt_id"] = wrongAttempt ? WRONG_ATTEMPT : ATTEMPT;
    payload["state"] = serverState;
    return Outcome::Response;
}
} // namespace AmuslateHttps

void checkProvisioningInput() {
    const std::string key(64, 'a');
    const std::string begin = "{\"ssid\":\"Bench Wi-Fi\",\"password\":\"test-only-passphrase\",\"setup_key\":\"" +
        key + "\"}";
    ProvisioningInput input;
    assert(parseProvisioningLine(begin.data(), begin.size(), true, input));
    assert(strcmp(input.network.ssid, "Bench Wi-Fi") == 0);
    assert(strcmp(input.network.password, "test-only-passphrase") == 0);
    assert(key == input.setupKey);
    assert(!parseProvisioningLine(begin.data(), begin.size(), false, input));
    assert(input.setupKey[0] == '\0' && input.network.password[0] == '\0');

    const std::string resume = "{\"ssid\":\"Guest\",\"password\":\"\"}  \t";
    assert(parseProvisioningLine(resume.data(), resume.size(), false, input));
    assert(strcmp(input.network.ssid, "Guest") == 0 && input.network.password[0] == '\0');
    assert(!parseProvisioningLine(resume.data(), resume.size(), true, input));
    const std::string malformed[] = {begin + begin, begin.substr(0, begin.size() - 1),
        "{\"ssid\":\"Bad\\u0000Network\",\"password\":\"\",\"setup_key\":\"" + key + "\"}",
        "{\"ssid\":\"Guest\",\"password\":\"short\",\"setup_key\":\"" + key + "\"}",
        "{\"ssid\":\"Guest\",\"password\":\"\",\"setup_key\":\"" + key + "\",\"extra\":true}",
        std::string(481, 'x')};
    for (const auto& bad : malformed) {
        assert(!parseProvisioningLine(bad.data(), bad.size(), true, input));
        assert(input.setupKey[0] == '\0' && input.network.password[0] == '\0');
    }
}

int main() {
    checkProvisioningInput();
    MemoryStore store;
    currentStore = &store;
    const std::string setupKey(64, 'f');
    DevicePairingClient beforeRestart(ORIGIN, "publishable", "CA", store);
    DeviceCheckinCredential credential;
    memset(credential.token, 'z', sizeof(credential.token));
    assert(!beforeRestart.readCheckinCredential(credential) && credential.token[0] == '\0');

    WiFi.state = 0;
    assert(beforeRestart.begin(HARDWARE, setupKey.c_str()).status == DevicePairingStatus::Retry);
    assert(!store.present && requests.empty());
    WiFi.state = WL_CONNECTED;
    store.rejectWrites = true;
    assert(beforeRestart.begin(HARDWARE, setupKey.c_str()).status == DevicePairingStatus::StorageError);
    assert(!store.present && requests.empty());

    store.rejectWrites = false;
    disconnect = true;
    assert(beforeRestart.begin(HARDWARE, setupKey.c_str()).status == DevicePairingStatus::Retry);
    assert(store.present && requests.size() == 1);
    const std::string localToken = store.saved.checkinToken;
    const std::string localPoll = store.saved.pollSecret;
    const std::string display = store.saved.displayCode;
    auto packet = readRequest(0);
    char codeDigest[65], pollDigest[65], tokenDigest[65];
    AmuslateIdentifiers::sha256Hex(display.c_str(), codeDigest);
    AmuslateIdentifiers::sha256Hex(localPoll.c_str(), pollDigest);
    AmuslateIdentifiers::sha256Hex(localToken.c_str(), tokenDigest);
    assert(strcmp(packet["display_code_hash"], codeDigest) == 0);
    assert(strcmp(packet["poll_secret_hash"], pollDigest) == 0);
    assert(strcmp(packet["checkin_token_hash"], tokenDigest) == 0);
    assert(requests[0].find(localToken) == std::string::npos);
    assert(requests[0].find(localPoll) == std::string::npos);
    assert(!packet["display_code"].is<const char*>());

    DevicePairingClient afterRestart(ORIGIN, "publishable", "CA", store);
    disconnect = false;
    assert(afterRestart.begin("OTHER-DEVICE", setupKey.c_str()).status == DevicePairingStatus::Conflict);
    auto pending = afterRestart.retryBegin();
    assert(pending.status == DevicePairingStatus::Pending && display == pending.displayCode);
    assert(requests.size() == 2 && requests[0] == requests[1]);
    assert(strcmp(store.saved.deviceId, DEVICE) == 0);

    DevicePairingClient wrongProject("https://other.example", "publishable", "CA", store);
    assert(wrongProject.poll().status == DevicePairingStatus::StorageError && requests.size() == 2);

    serverState = "expired";
    assert(afterRestart.poll().status == DevicePairingStatus::Expired);
    assert(store.saved.phase == DevicePairingPhase::Pending);
    wrongAttempt = true;
    assert(afterRestart.poll().status == DevicePairingStatus::Retry);
    wrongAttempt = false;
    wrongDevice = true;
    assert(afterRestart.poll().status == DevicePairingStatus::Retry);
    wrongDevice = false;

    serverState = "paired";
    store.rejectWrites = true;
    assert(afterRestart.poll().status == DevicePairingStatus::StorageError);
    assert(store.saved.phase == DevicePairingPhase::Pending && localPoll == store.saved.pollSecret);
    store.rejectWrites = false;
    auto paired = afterRestart.poll();
    assert(paired.status == DevicePairingStatus::Paired && strcmp(paired.deviceId, DEVICE) == 0);
    assert(paired.displayCode[0] == '\0' && store.saved.phase == DevicePairingPhase::Paired);
    assert(store.saved.setupKey[0] == '\0' && store.saved.pollSecret[0] == '\0' &&
           store.saved.displayCode[0] == '\0' && store.saved.attemptId[0] == '\0');
    assert(afterRestart.readCheckinCredential(credential) && localToken == credential.token);
    const auto sent = requests.size();
    assert(afterRestart.poll().status == DevicePairingStatus::Paired && requests.size() == sent);
    assert(afterRestart.localStatus().status == DevicePairingStatus::Paired);
    assert(!afterRestart.discardPending() && afterRestart.readCheckinCredential(credential));

    DeviceRecoveryDirectives directives;
    assert(afterRestart.heartbeat(0, 89, directives) == DeviceHeartbeatStatus::InvalidInput);
    assert(requests.size() == sent);
    assert(afterRestart.heartbeat(1796922000, 89, directives) == DeviceHeartbeatStatus::Accepted);
    assert(!directives.scanAuthorized && directives.locationRequestVersion == 19);
    packet = readRequest(sent);
    assert(packet["battery_pct"] == 89);
    assert(strcmp(packet["observed_at"], "2026-12-10T17:00:00Z") == 0);
    consent = true;
    assert(afterRestart.heartbeat(1796922000, 89, directives) == DeviceHeartbeatStatus::Accepted);
    assert(directives.scanAuthorized && directives.locationRequestVersion == 19);
    malformedDirectives = true;
    assert(afterRestart.heartbeat(1796922000, 89, directives) == DeviceHeartbeatStatus::Retry);
    assert(!directives.scanAuthorized && directives.locationRequestVersion == 0);
    statusCode = 401;
    assert(afterRestart.heartbeat(1796922000, -1, directives) == DeviceHeartbeatStatus::AccessDenied);
    assert(directives.locationRequestVersion == 0);
    assert(afterRestart.clearLocalPairing() && !afterRestart.readCheckinCredential(credential));
    assert(afterRestart.heartbeat(1796922000, 89, directives) == DeviceHeartbeatStatus::Unpaired);
    puts("DEVICE_PAIRING_HOST_PASSED: immutable retry, secret digests, reboot, scope, storage failure and credential-only heartbeat");
}
