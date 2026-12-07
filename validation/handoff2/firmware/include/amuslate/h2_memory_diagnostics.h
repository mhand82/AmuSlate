#pragma once

#if defined(ARDUINO_ARCH_ESP32) && defined(AMUSLATE_H2_MEMORY_DIAGNOSTICS)
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

namespace amuslate {

#if defined(ARDUINO_ARCH_ESP32) && defined(AMUSLATE_H2_MEMORY_DIAGNOSTICS)
class H2MemoryDiagnostics {
public:
    explicit H2MemoryDiagnostics(const char* operation) : operation_(operation) {
        report("begin");
    }
    ~H2MemoryDiagnostics() { report("end"); }
    H2MemoryDiagnostics(const H2MemoryDiagnostics&) = delete;
    H2MemoryDiagnostics& operator=(const H2MemoryDiagnostics&) = delete;

private:
    void report(const char* phase) const {
        constexpr uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
        const auto freeBytes = heap_caps_get_free_size(caps);
        const auto largestBytes = heap_caps_get_largest_free_block(caps);
        const auto minFreeBytes = heap_caps_get_minimum_free_size(caps);
        const auto stackFreeBytes = uxTaskGetStackHighWaterMark(nullptr);
        Serial.printf("H2MEM %s %s heap_free=%u heap_largest=%u heap_min=%u stack_min=%u\n",
                      operation_, phase, static_cast<unsigned>(freeBytes),
                      static_cast<unsigned>(largestBytes), static_cast<unsigned>(minFreeBytes),
                      static_cast<unsigned>(stackFreeBytes));
    }

    const char* operation_;
};
#else
class H2MemoryDiagnostics {
public:
    explicit constexpr H2MemoryDiagnostics(const char*) {}
};
#endif

}  // namespace amuslate
