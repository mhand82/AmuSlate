#pragma once

#include <stdint.h>
#include <time.h>

enum class DevicePairingPhase : uint8_t { Pending = 1, Paired = 2 };

struct DevicePairingRecord {
    uint8_t format = 1;
    DevicePairingPhase phase = DevicePairingPhase::Pending;
    char projectHash[65] = {};
    char hardwareUid[129] = {};
    char deviceId[37] = {};
    char attemptId[37] = {};
    char setupKey[65] = {};
    char displayCode[17] = {};
    char pollSecret[65] = {};
    char checkinToken[65] = {};
};

class DevicePairingStore {
public:
    enum class ReadResult { Empty, Loaded, Error };
    virtual ~DevicePairingStore() = default;
    virtual ReadResult read(DevicePairingRecord& record) = 0;
    // Commit the complete record atomically. Never store credentials in
    // unprotected LittleFS or in the default unencrypted NVS partition.
    virtual bool write(const DevicePairingRecord& record) = 0;
    virtual bool clear() = 0;
};

enum class DevicePairingStatus {
    NoPairing,
    Pending,
    Paired,
    Expired,
    Conflict,
    Denied,
    Retry,
    InvalidRequest,
    StorageError,
};

struct DevicePairingResult {
    DevicePairingStatus status = DevicePairingStatus::InvalidRequest;
    char deviceId[37] = {};
    char displayCode[17] = {};
};

struct DeviceCheckinCredential {
    char deviceId[37] = {};
    char token[65] = {};
};

enum class DeviceHeartbeatStatus { Accepted, Unpaired, AccessDenied, Retry, InvalidInput, StorageError };

struct DeviceRecoveryDirectives {
    bool scanAuthorized = false;
    uint64_t locationRequestVersion = 0;
};

// Call from one task. The setup UI supplies the console's own hardware UID
// and a key from the local provisioning channel.
class DevicePairingClient {
public:
    DevicePairingClient(const char* projectOrigin, const char* publicApiKey, const char* rootCaPem,
                        DevicePairingStore& store);

    DevicePairingResult begin(const char* hardwareUid, const char* setupKey);
    DevicePairingResult retryBegin();
    DevicePairingResult poll();
    DevicePairingResult localStatus();
    bool discardPending();

    bool readCheckinCredential(DeviceCheckinCredential& credential);

    // The explicit heartbeat sends only device identity, trusted UTC time
    // and optional battery telemetry. It never scans for location data.
    // Pass -1 for unknown battery percentage.
    DeviceHeartbeatStatus heartbeat(time_t observedAt, int batteryPct, DeviceRecoveryDirectives& directives);

    // Use for an explicitly abandoned pending attempt, or after the owner
    // has revoked the paired device server-side. This call is local only.
    bool clearLocalPairing();

private:
    const char* _projectOrigin;
    const char* _publicApiKey;
    const char* _rootCaPem;
    DevicePairingStore& _store;

    DevicePairingStatus load(DevicePairingRecord& record);
    DevicePairingResult send(DevicePairingRecord& record, bool opening);
};
