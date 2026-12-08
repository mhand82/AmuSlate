#pragma once
#include <cstddef>
#include <cstdint>
#include "amuslate_types.h"

namespace amuslate::hal {

class DisplayHal;
using DrawGrayscalePage = DisplayResult (*)(DisplayHal&, uint8_t, const void*);

struct AdcConfig {
    int pin{config::kPinBatteryAdc};
    uint8_t attenuationDb{11U};
    uint8_t widthBits{12U};
    uint16_t vrefMv{1100U};
    float dividerRatio{2.0f};
    bool calibrated{false};
};

struct WakeConfig {
    bool touchWakeEnabled{false};
    bool timerWakeEnabled{false};
    uint64_t sleepDurationUs{0ULL};
};

class DisplayHal {
public:
    virtual ~DisplayHal() = default;
    virtual DisplayResult init() = 0;
    virtual bool isInitialized() const noexcept = 0;
    virtual DisplayResult clearCanvas(GrayLevel level) = 0;
    virtual DisplayResult fillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, GrayLevel level) = 0;
    virtual DisplayResult drawPackedBitmap(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                           uint16_t strideBytes, const uint8_t* packed2Bpp,
                                           size_t len) = 0;
    virtual DisplayResult drawText(uint16_t x, uint16_t y, const char* text, GrayLevel fg, uint8_t scale = 1U) = 0;
    virtual DisplayResult beginGrayscaleFrame() = 0;
    // The callback must repaint the requested canvas deterministically, including
    // when a transport needs the same page once for each plane.
    virtual DisplayResult renderGrayscaleFrame(DrawGrayscalePage draw, const void* context) = 0;
    virtual DisplayResult submitCanvasPage(uint8_t pageIndex) = 0;
    virtual DisplayResult submitGrayscalePage(uint8_t pageIndex, const uint8_t* pageData2Bpp, size_t len) = 0;
    virtual DisplayResult commitGrayscaleFrame() = 0;
    virtual DisplayResult cancelGrayscaleFrame() = 0;
    virtual DisplayResult refreshFullGrayscale() = 0;
    virtual DisplayResult refreshPartialMonoZone(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                                 const uint8_t* monoData, size_t len) = 0;
    virtual uint8_t submittedPageMask() const noexcept = 0;
    virtual bool isFrameInProgress() const noexcept = 0;
};

class TouchHal {
public:
    virtual ~TouchHal() = default;
    virtual bool init(int intPin = config::kPinTouchInt, int rstPin = config::kPinTouchRst) = 0;
    virtual bool poll(TouchEvent& outEvent) = 0;
    virtual bool prepareWake(int intPin) = 0;
};

class HapticHal {
public:
    virtual ~HapticHal() = default;
    virtual bool init() = 0;
    virtual void setEnabled(bool enabled) noexcept = 0;
    virtual bool isEnabled() const noexcept = 0;
    virtual bool playEffect(uint8_t effectId, uint32_t cueHash, bool isLostDeviceRecovery = false) = 0;
};

class PowerHal {
public:
    virtual ~PowerHal() = default;
    virtual bool configureAdc(const AdcConfig& cfg) = 0;
    virtual BatteryReading readBattery(uint32_t nowMs) const = 0;
    virtual bool configureWakeSources(const WakeConfig& wakeCfg) = 0;
    virtual bool enterDeepSleep(const WakeConfig& wakeCfg, bool persistenceBarrierOk, bool txBarrierOk) = 0;
};

} // namespace amuslate::hal
