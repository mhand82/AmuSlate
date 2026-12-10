#include "console_setup.h"

#ifdef AMUSLATE_CONSOLE_PAIRING_SETUP

#include "../network/nvs_device_pairing_store.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <freertos/task.h>
#include <mbedtls/platform_util.h>
#include <time.h>

#if __has_include("pairing_config.h")
#include "pairing_config.h"
#else
#include "pairing_config.h.example"
#endif

namespace {
using namespace AmuslatePairingConfig;
using Screen = ConsoleSetup::Screen;
constexpr uint32_t WIFI_TIMEOUT_MS = 15000;
constexpr uint32_t CLOCK_TIMEOUT_MS = 10000;
constexpr uint32_t USB_TIMEOUT_MS = 90000;
constexpr uint32_t CODE_VISIBLE_MS = 120000;
constexpr time_t EARLIEST_TRUSTED_CLOCK = 1735689600; // 2025-01-01 UTC

class SetupConnection {
public:
    ~SetupConnection() {
        if (_started) WiFi.disconnect(true, false);
    }

    Screen connect(const PairingNetwork& network) {
        if (WiFi.status() != WL_CONNECTED) {
            if (!network.ssid[0] || WiFi.getMode() != WIFI_OFF) return Screen::NoConnection;
            WiFi.persistent(false);
            if (!WiFi.mode(WIFI_STA)) return Screen::NoConnection;
            _started = true;
            WiFi.begin(network.ssid, network.password);
            const uint32_t startedAt = millis();
            while (WiFi.status() != WL_CONNECTED && millis() - startedAt < WIFI_TIMEOUT_MS) delay(100);
            if (WiFi.status() != WL_CONNECTED) return Screen::NoConnection;
        }
        if (time(nullptr) < EARLIEST_TRUSTED_CLOCK) {
            configTime(0, 0, TIME_SERVER);
            const uint32_t startedAt = millis();
            while (time(nullptr) < EARLIEST_TRUSTED_CLOCK && millis() - startedAt < CLOCK_TIMEOUT_MS) delay(100);
            if (time(nullptr) < EARLIEST_TRUSTED_CLOCK) return Screen::NoClock;
        }
        return Screen::Working;
    }

private:
    bool _started = false;
};

Screen displayStatus(DevicePairingStatus status, bool inspect) {
    switch (status) {
        case DevicePairingStatus::NoPairing: return Screen::NeedsKey;
        case DevicePairingStatus::Pending: return inspect ? Screen::Resume : Screen::WaitingForOwner;
        case DevicePairingStatus::Paired: return Screen::Paired;
        case DevicePairingStatus::Expired: return Screen::Expired;
        case DevicePairingStatus::Denied:
        case DevicePairingStatus::InvalidRequest:
        case DevicePairingStatus::Conflict: return Screen::Denied;
        case DevicePairingStatus::StorageError: return Screen::StorageError;
        case DevicePairingStatus::Retry: return Screen::Retry;
    }
    return Screen::Retry;
}
} // namespace

void ConsoleSetup::open() {
    if (isOpen()) return;
    resetUsb();
    if (!_hardwareId[0]) {
        uint8_t mac[6] = {};
        if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) {
            setScreen(Screen::Unconfigured);
            return;
        }
        snprintf(_hardwareId, sizeof(_hardwareId), "ESP32-%02X%02X%02X%02X%02X%02X",
            mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    }
    if (!PROJECT_ORIGIN[0] || !PUBLISHABLE_KEY[0] || !ROOT_CA_PEM[0] || !TIME_SERVER[0]) {
        setScreen(Screen::Unconfigured);
        return;
    }
    if (!startWorker()) {
        setScreen(Screen::StorageError);
        return;
    }
    if (_busy) {
        _reopenedWhileBusy = true;
        setScreen(Screen::Working);
        return;
    }
    enqueue(Job::Inspect);
}

void ConsoleSetup::close() {
    resetUsb();
    mbedtls_platform_zeroize(&_network, sizeof(_network));
    _hasNetwork = false;
    _reopenedWhileBusy = false;
    setScreen(Screen::Home);
}

void ConsoleSetup::activate() {
    if (_busy) return;
    switch (_screen) {
        case Screen::NeedsKey: armUsb(Job::Begin); break;
        case Screen::Resume:
        case Screen::WaitingForOwner: requestNetwork(Job::Resume); break;
        case Screen::Paired:
        case Screen::Verified: requestNetwork(Job::Verify); break;
        case Screen::Expired:
        case Screen::Denied: replacePending(); break;
        case Screen::Revoked: setScreen(Screen::ConfirmForget); break;
        case Screen::ConfirmForget: enqueue(Job::Forget); break;
        case Screen::UsbInvalid: armUsb(_usbJob); break;
        case Screen::NoConnection:
        case Screen::NoClock:
            armUsb(_retryJob);
            break;
        case Screen::Retry: requestNetwork(_retryJob); break;
        case Screen::Cleared: armUsb(Job::Begin); break;
        default: break;
    }
}

void ConsoleSetup::replacePending() {
    if (_busy || (_screen != Screen::Resume && _screen != Screen::Expired &&
                  _screen != Screen::Denied && _screen != Screen::Retry)) return;
    enqueue(Job::Discard);
}

void ConsoleSetup::tick() {
    if (_screen == Screen::UsbInput) readUsb();
    if (_screen == Screen::WaitingForOwner && millis() - _shownAt >= CODE_VISIBLE_MS) setScreen(Screen::Resume);

    Reply reply;
    if (!_replies || xQueueReceive(_replies, &reply, 0) != pdTRUE) return;
    _busy = false;
    if (isOpen()) {
        if (_reopenedWhileBusy) {
            _reopenedWhileBusy = false;
            enqueue(Job::Inspect);
        } else {
            acceptReply(reply);
        }
    }
    mbedtls_platform_zeroize(reply.code, sizeof(reply.code));
}

bool ConsoleSetup::takeRedraw() {
    const bool shouldRedraw = _changed;
    _changed = false;
    return shouldRedraw;
}

bool ConsoleSetup::acceptsSetupKey() const {
    return _usbJob == Job::Begin;
}

bool ConsoleSetup::startWorker() {
    if (_jobs) return true;
    _jobs = xQueueCreate(1, sizeof(Job));
    _replies = xQueueCreate(1, sizeof(Reply));
    if (_jobs && _replies &&
        xTaskCreate(runWorker, "console-pair", 9216, this, 1, nullptr) == pdPASS) return true;
    if (_jobs) vQueueDelete(_jobs);
    if (_replies) vQueueDelete(_replies);
    _jobs = nullptr;
    _replies = nullptr;
    return false;
}

bool ConsoleSetup::enqueue(Job job, const char* key) {
    if (_busy || !_jobs) return false;
    _workerInput = {};
    _workerInput.network = _network;
    if (key) strlcpy(_workerInput.setupKey, key, sizeof(_workerInput.setupKey));
    if (xQueueSend(_jobs, &job, 0) != pdTRUE) {
        mbedtls_platform_zeroize(&_workerInput, sizeof(_workerInput));
        setScreen(Screen::StorageError);
        return false;
    }
    _busy = true;
    setScreen(Screen::Working);
    return true;
}

void ConsoleSetup::requestNetwork(Job job) {
    if (_hasNetwork || WiFi.status() == WL_CONNECTED) enqueue(job);
    else armUsb(job);
}

void ConsoleSetup::armUsb(Job job) {
    resetUsb();
    _usbJob = job;
    for (size_t i = 0; i < 1024 && Serial.available(); ++i) Serial.read();
    if (Serial.available()) {
        setScreen(Screen::UsbInvalid);
        return;
    }
    _usbOpenedAt = millis();
    setScreen(Screen::UsbInput);
    Serial.println(job == Job::Begin ? "AMUSLATE_SETUP_READY KEY" : "AMUSLATE_SETUP_READY NETWORK");
}

void ConsoleSetup::readUsb() {
    if (millis() - _usbOpenedAt >= USB_TIMEOUT_MS) {
        resetUsb();
        setScreen(Screen::UsbInvalid);
        return;
    }
    for (size_t i = 0; i < 64 && Serial.available(); ++i) {
        const int byte = Serial.read();
        if (byte < 0) break;
        if (byte == '\r' || byte == '\n') {
            ProvisioningInput input;
            const bool valid = !_lineRejected && parseProvisioningLine(_line, _lineLength, acceptsSetupKey(), input);
            resetUsb();
            if (valid) {
                _network = input.network;
                _hasNetwork = true;
                enqueue(_usbJob, _usbJob == Job::Begin ? input.setupKey : nullptr);
            } else {
                setScreen(Screen::UsbInvalid);
            }
            mbedtls_platform_zeroize(&input, sizeof(input));
            return;
        }
        if (!_lineRejected && _lineLength == sizeof(_line) - 1) {
            mbedtls_platform_zeroize(_line, sizeof(_line));
            _lineRejected = true;
        }
        if (!_lineRejected) _line[_lineLength++] = static_cast<char>(byte);
    }
}

void ConsoleSetup::resetUsb() {
    mbedtls_platform_zeroize(_line, sizeof(_line));
    _lineLength = 0;
    _lineRejected = false;
}

void ConsoleSetup::setScreen(Screen screen) {
    mbedtls_platform_zeroize(_code, sizeof(_code));
    _screen = screen;
    _changed = true;
}

void ConsoleSetup::acceptReply(const Reply& reply) {
    if (reply.screen == Screen::Retry || reply.screen == Screen::NoConnection || reply.screen == Screen::NoClock) {
        _retryJob = reply.screen == Screen::Retry && reply.job == Job::Begin ? Job::Resume : reply.job;
    }
    setScreen(reply.screen);
    if (reply.screen == Screen::WaitingForOwner) {
        strlcpy(_code, reply.code, sizeof(_code));
        _shownAt = millis();
    }
}

void ConsoleSetup::runWorker(void* context) {
    auto& setup = *static_cast<ConsoleSetup*>(context);
    Job job;
    while (xQueueReceive(setup._jobs, &job, portMAX_DELAY) == pdTRUE) {
        ProvisioningInput input = setup._workerInput;
        mbedtls_platform_zeroize(&setup._workerInput, sizeof(setup._workerInput));
        Reply reply = setup.execute(job, input);
        mbedtls_platform_zeroize(&input, sizeof(input));
        xQueueSend(setup._replies, &reply, portMAX_DELAY);
        mbedtls_platform_zeroize(reply.code, sizeof(reply.code));
    }
    vTaskDelete(nullptr);
}

ConsoleSetup::Reply ConsoleSetup::execute(Job job, const ProvisioningInput& input) {
    // Only the worker accesses this partition and the pairing client.
    static NvsDevicePairingStore store("pairing_nvs", "pairing_keys");
    static DevicePairingClient client(PROJECT_ORIGIN, PUBLISHABLE_KEY, ROOT_CA_PEM, store);
    if (!store.begin()) return {job, Screen::StorageError};
    if (job == Job::Inspect) return {job, displayStatus(client.localStatus().status, true)};
    if (job == Job::Discard) return {job, client.discardPending() ? Screen::Cleared : Screen::StorageError};
    if (job == Job::Forget) return {job, client.clearLocalPairing() ? Screen::Cleared : Screen::StorageError};

    SetupConnection connection;
    const auto connected = connection.connect(input.network);
    if (connected != Screen::Working) return {job, connected};

    if (job == Job::Verify) {
        DeviceRecoveryDirectives directives;
        switch (client.heartbeat(time(nullptr), -1, directives)) {
            case DeviceHeartbeatStatus::Accepted: return {job, Screen::Verified};
            case DeviceHeartbeatStatus::AccessDenied: return {job, Screen::Revoked};
            case DeviceHeartbeatStatus::StorageError: return {job, Screen::StorageError};
            case DeviceHeartbeatStatus::Unpaired: return {job, Screen::NeedsKey};
            default: return {job, Screen::Retry};
        }
    }

    DevicePairingResult result = job == Job::Begin ? client.begin(_hardwareId, input.setupKey) : client.poll();
    // If a reset interrupted the first request before the server saw it,
    // resend the stored attempt with the same code, proof and check-in digest.
    if (job == Job::Resume && result.status == DevicePairingStatus::Denied) result = client.retryBegin();
    Reply reply {job, displayStatus(result.status, false)};
    if (reply.screen == Screen::WaitingForOwner) strlcpy(reply.code, result.displayCode, sizeof(reply.code));
    mbedtls_platform_zeroize(result.displayCode, sizeof(result.displayCode));
    return reply;
}

#endif
