#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include "hardware_hal.h"

namespace amuslate::hal {

struct SpiTransport {
    virtual ~SpiTransport() = default;
    virtual bool begin(int csPin, int dcPin, int rstPin, int busyPin) = 0;
    virtual bool writeCommand(uint8_t cmd) = 0;
    virtual bool writeData(const uint8_t* data, size_t len) = 0;
    // Must select the verified panel RAM window and plane for this page.
    // No generic command sequence is assumed for unverified hardware.
    virtual bool beginGrayscalePlanePage(uint8_t, uint8_t) { return false; }
    virtual bool usesSequentialGrayscalePlanes() const { return false; }
    virtual bool initializeSequentialGrayscalePanel() { return false; }
    virtual bool beginSequentialGrayscalePlane(uint8_t) { return false; }
    virtual void abortSequentialGrayscaleFrame() {}
    virtual bool waitBusy(uint32_t timeoutMs) = 0;
    virtual void hardwareReset(int rstPin) = 0;
};

struct I2cTransport {
    virtual ~I2cTransport() = default;
    virtual bool probeAddress(uint8_t addr) = 0;
    virtual bool writeReg(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) = 0;
    virtual bool readReg(uint8_t addr, uint8_t reg, uint8_t* outData, size_t len) = 0;
    // Implementations must transmit register MSB then LSB, without truncation.
    virtual bool readReg16(uint8_t, uint16_t, uint8_t*, size_t) { return false; }
    virtual bool writeReg16(uint8_t, uint16_t, const uint8_t*, size_t) { return false; }
    virtual void setPinLevel(int pin, bool high) = 0;
    virtual void setPinInput(int pin) = 0;
    virtual bool readPinLevel(int pin) const = 0;
    virtual void delayMs(uint32_t ms) = 0;
};

struct AdcDriver {
    virtual ~AdcDriver() = default;
    virtual bool configure(const AdcConfig& cfg) = 0;
    virtual int readRaw(int pin) const = 0;
};

struct SleepDriver {
    virtual ~SleepDriver() = default;
    virtual bool applyWakeConfig(const WakeConfig& cfg) = 0;
    virtual bool deepSleepNow() = 0;
};

struct DisplayPins {
    int cs = config::kPinDisplayCs;
    int dc = config::kPinDisplayDc;
    int rst = config::kPinDisplayRst;
    int busy = config::kPinDisplayBusy;
};

// Bounded 16,000-byte single-page staging buffer (80 rows x 800 px x 2 bpp / 8).
// Preserves non-PSRAM ESP32-WROOM-32D memory limits without allocating 96,000 bytes at once.
class Gdey075T7DisplayHal final : public DisplayHal {
public:
    explicit Gdey075T7DisplayHal(SpiTransport* spi = nullptr, DisplayPins pins = {}) noexcept;

    DisplayResult init() override;
    bool isInitialized() const noexcept override { return initialized_; }
    DisplayResult clearCanvas(GrayLevel level) override;
    DisplayResult fillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, GrayLevel level) override;
    DisplayResult drawPackedBitmap(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                   uint16_t strideBytes, const uint8_t* packed2Bpp,
                                   size_t len) override;
    DisplayResult drawText(uint16_t x, uint16_t y, const char* text, GrayLevel fg, uint8_t scale = 1U) override;
    DisplayResult beginGrayscaleFrame() override;
    DisplayResult renderGrayscaleFrame(DrawGrayscalePage draw, const void* context) override;
    DisplayResult submitCanvasPage(uint8_t pageIndex) override;
    DisplayResult submitGrayscalePage(uint8_t pageIndex, const uint8_t* pageData2Bpp, size_t len) override;
    DisplayResult commitGrayscaleFrame() override;
    DisplayResult cancelGrayscaleFrame() override;
    DisplayResult refreshFullGrayscale() override;
    DisplayResult refreshPartialMonoZone(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                         const uint8_t* monoData, size_t len) override;
    uint8_t submittedPageMask() const noexcept override { return pageMask_; }
    bool isFrameInProgress() const noexcept override { return frameActive_; }
    uint8_t partialRefreshCounter() const noexcept { return partialRefreshCount_; }
    uint32_t fullRefreshCounter() const noexcept { return fullRefreshCount_; }

private:
    DisplayResult submitPage(uint8_t pageIndex, const uint8_t* data, size_t len);
    bool streamPageToPanel(uint8_t pageIndex, const uint8_t* pageData2Bpp);
    bool streamPlaneRows(uint8_t plane, const uint8_t* pageData2Bpp);
    bool triggerPanelRefresh(bool fullGrayscale);
    static uint8_t grayTo2Bit(GrayLevel level) noexcept;

    SpiTransport* spi_{nullptr};
    DisplayPins pins_;
    bool initialized_{false};
    bool frameActive_{false};
    uint8_t pageMask_{0U};
    uint8_t partialRefreshCount_{0U};
    uint32_t fullRefreshCount_{0U};
    std::array<uint8_t, config::kPageGrayscaleBytes> stageBuf_{};
};

class Gt911TouchHal final : public TouchHal {
public:
    explicit Gt911TouchHal(I2cTransport* i2c = nullptr) noexcept;
    bool init(int intPin = config::kPinTouchInt, int rstPin = config::kPinTouchRst) override;
    // Use when board wiring does not permit driving INT or RESET.
    bool initPolling(uint8_t address);
    bool poll(TouchEvent& outEvent) override;
    bool prepareWake(int intPin) override;
    uint8_t activeAddress() const noexcept { return addr_; }

private:
    I2cTransport* i2c_{nullptr};
    int intPin_{config::kPinTouchInt};
    int rstPin_{config::kPinTouchRst};
    uint8_t addr_{0U};
    bool initialized_{false};
    bool wasDown_{false};
    TouchPoint lastPoint_{};
};

class Drv2605LHapticHal final : public HapticHal {
public:
    explicit Drv2605LHapticHal(I2cTransport* i2c = nullptr) noexcept;
    bool init() override;
    void setEnabled(bool enabled) noexcept override { enabled_ = enabled; }
    bool isEnabled() const noexcept override { return enabled_; }
    bool playEffect(uint8_t effectId, uint32_t cueHash, bool isLostDeviceRecovery = false) override;

private:
    I2cTransport* i2c_{nullptr};
    bool initialized_{false};
    bool enabled_{true};
    uint32_t lastCueHash_{0U};
    bool hasLastCue_{false};
};

class Esp32PowerHal final : public PowerHal {
public:
    Esp32PowerHal(AdcDriver* adc = nullptr, SleepDriver* sleep = nullptr) noexcept;
    bool configureAdc(const AdcConfig& cfg) override;
    BatteryReading readBattery(uint32_t nowMs) const override;
    bool configureWakeSources(const WakeConfig& wakeCfg) override;
    bool enterDeepSleep(const WakeConfig& wakeCfg, bool persistenceBarrierOk, bool txBarrierOk) override;

private:
    AdcDriver* adc_{nullptr};
    SleepDriver* sleep_{nullptr};
    AdcConfig adcCfg_{};
    bool adcConfigured_{false};
    bool wakeConfigured_{false};
    WakeConfig lastWakeCfg_{};
};

} // namespace amuslate::hal
