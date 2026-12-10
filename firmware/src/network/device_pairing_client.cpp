#include "device_pairing_client.h"

#include "online_identifiers.h"
#include "supabase_https.h"

#include <WiFi.h>
#include <mbedtls/platform_util.h>

namespace {
using AmuslateIdentifiers::createUuid;
using AmuslateIdentifiers::isLowerHex;
using AmuslateIdentifiers::isUuid;
using AmuslateIdentifiers::randomHex;
using AmuslateIdentifiers::sha256Hex;

constexpr const char* PAIRING_PATH = "/functions/v1/device-pairing";

class ScopedRecord {
public:
    ~ScopedRecord() { mbedtls_platform_zeroize(&record, sizeof(record)); }
    DevicePairingRecord record;
};

bool validHardwareUid(const char* uid) {
    if (!uid) return false;
    const size_t size = strnlen(uid, 129);
    if (size < 4 || size > 128) return false;
    for (size_t i = 0; i < size; ++i) {
        const char digit = uid[i];
        const bool ascii = (digit >= 'A' && digit <= 'Z') || (digit >= 'a' && digit <= 'z') ||
                           (digit >= '0' && digit <= '9');
        if (!ascii && (i == 0 || (digit != '_' && digit != '-' && digit != '.' && digit != ':'))) {
            return false;
        }
    }
    return true;
}

DevicePairingResult result(DevicePairingStatus status, const char* deviceId = nullptr,
                           const char* displayCode = nullptr) {
    DevicePairingResult value;
    value.status = status;
    if (deviceId) strlcpy(value.deviceId, deviceId, sizeof(value.deviceId));
    if (displayCode) strlcpy(value.displayCode, displayCode, sizeof(value.displayCode));
    return value;
}

} // namespace

DevicePairingClient::DevicePairingClient(const char* projectOrigin, const char* publicApiKey,
                                         const char* rootCaPem, DevicePairingStore& store)
    : _projectOrigin(projectOrigin), _publicApiKey(publicApiKey), _rootCaPem(rootCaPem), _store(store) {}

DevicePairingStatus DevicePairingClient::load(DevicePairingRecord& record) {
    switch (_store.read(record)) {
        case DevicePairingStore::ReadResult::Empty: return DevicePairingStatus::NoPairing;
        case DevicePairingStore::ReadResult::Error: return DevicePairingStatus::StorageError;
        case DevicePairingStore::ReadResult::Loaded: break;
    }

    char projectHash[65];
    if (!_projectOrigin || !sha256Hex(_projectOrigin, projectHash) || !isLowerHex(record.projectHash, 64) ||
        strcmp(record.projectHash, projectHash) != 0 || record.format != 1 ||
        !validHardwareUid(record.hardwareUid) || !isLowerHex(record.checkinToken, 64)) {
        return DevicePairingStatus::StorageError;
    }
    if (record.phase == DevicePairingPhase::Paired && isUuid(record.deviceId)) {
        return DevicePairingStatus::Paired;
    }
    if (record.phase != DevicePairingPhase::Pending || !isUuid(record.attemptId) ||
        !isLowerHex(record.setupKey, 64) || !isLowerHex(record.displayCode, 16) ||
        !isLowerHex(record.pollSecret, 64) || (record.deviceId[0] != '\0' && !isUuid(record.deviceId))) {
        return DevicePairingStatus::StorageError;
    }
    return DevicePairingStatus::Pending;
}

DevicePairingResult DevicePairingClient::begin(const char* hardwareUid, const char* setupKey) {
    if (!validHardwareUid(hardwareUid) || !isLowerHex(setupKey, 64) || !_projectOrigin) {
        return result(DevicePairingStatus::InvalidRequest);
    }
    ScopedRecord local;
    auto& attempt = local.record;
    const auto state = load(attempt);
    if (state == DevicePairingStatus::Pending) {
        if (strcmp(attempt.hardwareUid, hardwareUid) != 0 || strcmp(attempt.setupKey, setupKey) != 0) {
            return result(DevicePairingStatus::Conflict);
        }
        return send(attempt, true);
    }
    if (state == DevicePairingStatus::Paired) {
        return strcmp(attempt.hardwareUid, hardwareUid) == 0
            ? result(state, attempt.deviceId) : result(DevicePairingStatus::Conflict);
    }
    if (state != DevicePairingStatus::NoPairing) return result(state);
    // ESP32's hardware RNG receives fresh RF entropy while Wi-Fi is up.
    if (WiFi.status() != WL_CONNECTED) return result(DevicePairingStatus::Retry);

    attempt = {};
    if (!sha256Hex(_projectOrigin, attempt.projectHash)) return result(DevicePairingStatus::Retry);
    strlcpy(attempt.hardwareUid, hardwareUid, sizeof(attempt.hardwareUid));
    strlcpy(attempt.setupKey, setupKey, sizeof(attempt.setupKey));
    createUuid(attempt.attemptId);
    randomHex(attempt.displayCode, 8);
    randomHex(attempt.pollSecret, 32);
    randomHex(attempt.checkinToken, 32);
    if (!_store.write(attempt)) return result(DevicePairingStatus::StorageError);
    return send(attempt, true);
}

DevicePairingResult DevicePairingClient::retryBegin() {
    ScopedRecord local;
    const auto state = load(local.record);
    if (state == DevicePairingStatus::Paired) return result(state, local.record.deviceId);
    if (state != DevicePairingStatus::Pending) return result(state);
    return send(local.record, true);
}

DevicePairingResult DevicePairingClient::poll() {
    ScopedRecord local;
    const auto state = load(local.record);
    if (state == DevicePairingStatus::Paired) return result(state, local.record.deviceId);
    if (state != DevicePairingStatus::Pending) return result(state);
    return send(local.record, false);
}

DevicePairingResult DevicePairingClient::send(DevicePairingRecord& attempt, bool opening) {
    char displayHash[65];
    char pollHash[65];
    char checkinHash[65];
    JsonDocument request;
    request["action"] = opening ? "begin" : "poll";
    request["attempt_id"] = attempt.attemptId;
    if (opening) {
        request["hardware_uid"] = attempt.hardwareUid;
        request["setup_key"] = attempt.setupKey;
        if (!sha256Hex(attempt.displayCode, displayHash) || !sha256Hex(attempt.pollSecret, pollHash) ||
            !sha256Hex(attempt.checkinToken, checkinHash)) return result(DevicePairingStatus::Retry);
        request["display_code_hash"] = displayHash;
        request["poll_secret_hash"] = pollHash;
        request["checkin_token_hash"] = checkinHash;
    } else {
        request["poll_secret"] = attempt.pollSecret;
    }

    int httpStatus;
    JsonDocument response;
    const auto outcome = AmuslateHttps::postJson(_projectOrigin, PAIRING_PATH, _publicApiKey, _rootCaPem,
        nullptr, request, httpStatus, response);
    if (outcome == AmuslateHttps::Outcome::InvalidRequest) return result(DevicePairingStatus::InvalidRequest);
    if (outcome == AmuslateHttps::Outcome::Unavailable) return result(DevicePairingStatus::Retry);
    if (httpStatus == 403) return result(DevicePairingStatus::Denied);
    if (httpStatus == 409) return result(DevicePairingStatus::Conflict);
    if (httpStatus == 400) return result(DevicePairingStatus::InvalidRequest);
    const char* deviceId = response["device_id"] | "";
    if (httpStatus != 200 || !isUuid(deviceId) ||
        strcmp(response["attempt_id"] | "", attempt.attemptId) != 0 ||
        (attempt.deviceId[0] != '\0' && strcmp(deviceId, attempt.deviceId) != 0)) {
        return result(DevicePairingStatus::Retry);
    }

    const char* remoteState = response["state"] | "";
    if (strcmp(remoteState, "expired") == 0) return result(DevicePairingStatus::Expired, deviceId);
    if (strcmp(remoteState, "pending") == 0) {
        if (attempt.deviceId[0] == '\0') {
            strlcpy(attempt.deviceId, deviceId, sizeof(attempt.deviceId));
            if (!_store.write(attempt)) return result(DevicePairingStatus::StorageError);
        }
        return result(DevicePairingStatus::Pending, deviceId, attempt.displayCode);
    }
    if (opening || strcmp(remoteState, "paired") != 0) return result(DevicePairingStatus::Retry);

    strlcpy(attempt.deviceId, deviceId, sizeof(attempt.deviceId));
    attempt.phase = DevicePairingPhase::Paired;
    mbedtls_platform_zeroize(attempt.attemptId, sizeof(attempt.attemptId));
    mbedtls_platform_zeroize(attempt.setupKey, sizeof(attempt.setupKey));
    mbedtls_platform_zeroize(attempt.displayCode, sizeof(attempt.displayCode));
    mbedtls_platform_zeroize(attempt.pollSecret, sizeof(attempt.pollSecret));
    // One atomic replacement leaves either a retryable pending attempt or
    // the active credential after a reset, including a lost first poll.
    if (!_store.write(attempt)) return result(DevicePairingStatus::StorageError);
    return result(DevicePairingStatus::Paired, deviceId);
}

DevicePairingResult DevicePairingClient::localStatus() {
    ScopedRecord record;
    const auto state = load(record.record);
    return result(state, state == DevicePairingStatus::Paired ? record.record.deviceId : nullptr);
}

bool DevicePairingClient::discardPending() {
    ScopedRecord record;
    const auto state = load(record.record);
    return state == DevicePairingStatus::NoPairing ||
           (state == DevicePairingStatus::Pending && _store.clear());
}

bool DevicePairingClient::readCheckinCredential(DeviceCheckinCredential& credential) {
    mbedtls_platform_zeroize(&credential, sizeof(credential));
    ScopedRecord local;
    if (load(local.record) != DevicePairingStatus::Paired) return false;
    strlcpy(credential.deviceId, local.record.deviceId, sizeof(credential.deviceId));
    strlcpy(credential.token, local.record.checkinToken, sizeof(credential.token));
    return true;
}

DeviceHeartbeatStatus DevicePairingClient::heartbeat(time_t observedAt, int batteryPct,
                                                      DeviceRecoveryDirectives& directives) {
    directives = {};
    tm utc = {};
    char timestamp[25];
    if (observedAt <= 0 || batteryPct < -1 || batteryPct > 100 || !gmtime_r(&observedAt, &utc) ||
        strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", &utc) != 20) {
        return DeviceHeartbeatStatus::InvalidInput;
    }

    ScopedRecord local;
    switch (load(local.record)) {
        case DevicePairingStatus::NoPairing:
        case DevicePairingStatus::Pending: return DeviceHeartbeatStatus::Unpaired;
        case DevicePairingStatus::StorageError: return DeviceHeartbeatStatus::StorageError;
        case DevicePairingStatus::Paired: break;
        default: return DeviceHeartbeatStatus::Retry;
    }
    JsonDocument request;
    request["device_id"] = local.record.deviceId;
    request["observed_at"] = timestamp;
    if (batteryPct >= 0) request["battery_pct"] = batteryPct;

    int httpStatus;
    JsonDocument response;
    const auto outcome = AmuslateHttps::postJson(_projectOrigin, "/functions/v1/device-check-in",
        _publicApiKey, _rootCaPem, nullptr, request, httpStatus, response, local.record.checkinToken);
    if (outcome == AmuslateHttps::Outcome::InvalidRequest) return DeviceHeartbeatStatus::InvalidInput;
    if (outcome == AmuslateHttps::Outcome::Unavailable) return DeviceHeartbeatStatus::Retry;
    if (httpStatus == 401 || httpStatus == 403) return DeviceHeartbeatStatus::AccessDenied;
    if (httpStatus != 200 || !(response["accepted"] | false)) return DeviceHeartbeatStatus::Retry;

    const JsonObjectConst fields = response["directives"].as<JsonObjectConst>();
    const uint64_t requestVersion = fields["location_request_version"] | uint64_t(0);
    if (!fields["location_tracking_enabled"].is<bool>() || !fields["is_lost"].is<bool>() ||
        !fields["request_location_next_wake"].is<bool>() ||
        !fields["location_request_version"].is<uint64_t>() || requestVersion == 0) {
        return DeviceHeartbeatStatus::Retry;
    }
    directives.scanAuthorized = fields["location_tracking_enabled"].as<bool>() &&
        (fields["is_lost"].as<bool>() || fields["request_location_next_wake"].as<bool>());
    directives.locationRequestVersion = requestVersion;
    return DeviceHeartbeatStatus::Accepted;
}

bool DevicePairingClient::clearLocalPairing() {
    return _store.clear();
}
