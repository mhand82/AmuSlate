#pragma once

#ifdef AMUSLATE_CONSOLE_PAIRING_SETUP

#include "provisioning_input.h"
#include "../network/device_pairing_client.h"

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

class ConsoleSetup {
public:
    enum class Screen {
        Home, Unconfigured, StorageError, Working, NeedsKey, UsbInput, UsbInvalid,
        Resume, WaitingForOwner, Paired, Verified, Expired, Denied, Revoked, ConfirmForget, Retry,
        NoConnection, NoClock, Cleared,
    };

    void open();
    void close();
    void activate();
    void replacePending();
    void tick();
    bool takeRedraw();
    bool isOpen() const { return _screen != Screen::Home; }

    Screen screen() const { return _screen; }
    const char* hardwareId() const { return _hardwareId; }
    const char* displayCode() const { return _code; }
    bool acceptsSetupKey() const;

private:
    enum class Job : uint8_t { Inspect, Begin, Resume, Verify, Discard, Forget };
    struct Reply {
        Job job;
        Screen screen;
        char code[17] = {};
    };

    QueueHandle_t _jobs = nullptr;
    QueueHandle_t _replies = nullptr;
    bool _busy = false;
    bool _reopenedWhileBusy = false;
    bool _changed = false;
    bool _hasNetwork = false;
    bool _lineRejected = false;
    Screen _screen = Screen::Home;
    Job _usbJob = Job::Begin;
    Job _retryJob = Job::Resume;
    uint32_t _usbOpenedAt = 0;
    uint32_t _shownAt = 0;
    size_t _lineLength = 0;
    char _hardwareId[19] = {};
    char _code[17] = {};
    char _line[481] = {};
    PairingNetwork _network;
    ProvisioningInput _workerInput;

    bool startWorker();
    bool enqueue(Job job, const char* key = nullptr);
    void requestNetwork(Job job);
    void armUsb(Job job);
    void readUsb();
    void resetUsb();
    void setScreen(Screen screen);
    void acceptReply(const Reply& reply);
    static void runWorker(void* context);
    Reply execute(Job job, const ProvisioningInput& input);
};

#endif
