#pragma once

#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include "amuslate/h2_esp32_console.h"

namespace amuslate {

// Called before the interactive UI starts. The caller owns the decision to sleep.
template<class ReadBattery>
Status runH3ScheduledWake(H2Esp32Console& console, H2DurableFiles& files,
                          core::ResourceCoordinator& resources, uint32_t taskId,
                          ReadBattery readBattery, std::optional<unsigned> batteryPercent,
                          H3CheckinReceipt& receipt) {
    H3WakeWindow window(millis(), 45000);
    bool timeRequested = false;
    bool timeInstalled = false;
    for (;;) {
        if (!timeRequested && WiFi.status() == WL_CONNECTED) {
            configTime(0, 0, "time.cloudflare.com", "pool.ntp.org");
            timeRequested = true;
        }
        if (timeRequested && !timeInstalled) {
            const auto epoch = time(nullptr);
            if (epoch > 1700000000) timeInstalled = console.installTrustedTime(epoch);
        }
        auto result = Status::IoFail;
        const auto action = console.pollWakeHeartbeat(window, files, resources, taskId,
                                                       readBattery(millis()), batteryPercent,
                                                       receipt, result);
        if (action == H3WakeAction::Attempt) return result;
        if (action == H3WakeAction::Finished) return Status::IoFail;
        delay(20);
    }
}

} // namespace amuslate
#endif
