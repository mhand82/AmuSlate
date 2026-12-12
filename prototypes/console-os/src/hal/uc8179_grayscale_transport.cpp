#include "amuslate/uc8179_grayscale_transport.h"

namespace amuslate::hal {
namespace {
constexpr uint8_t kWriteMsb = 0x10;
constexpr uint8_t kWriteLsb = 0x13;
constexpr uint8_t kRefresh = 0x12;
constexpr size_t kPlaneBytes = config::kDisplayWidth * config::kDisplayHeight / 8;
}

bool Uc8179GrayscaleTransport::begin(int cs, int dc, int rst, int busy) {
    configured_ = false;
    phase_ = Phase::Idle;
    remaining_ = 0;
    started_ = setup_ && bus_.begin(cs, dc, rst, busy);
    return started_;
}

void Uc8179GrayscaleTransport::hardwareReset(int rst) {
    if (!started_) return;
    configured_ = false;
    phase_ = Phase::Idle;
    remaining_ = 0;
    bus_.hardwareReset(rst);
}

bool Uc8179GrayscaleTransport::initializeSequentialGrayscalePanel() {
    if (!started_ || configured_ || phase_ != Phase::Idle) return false;
    configured_ = setup_(bus_);
    return configured_;
}

bool Uc8179GrayscaleTransport::beginSequentialGrayscalePlane(uint8_t plane) {
    if (!configured_ || phase_ == Phase::Refreshing || plane > 1) return false;
    if (plane == 1 && (phase_ != Phase::Msb || remaining_ != 0)) return false;

    if (!bus_.writeCommand(plane == 0 ? kWriteMsb : kWriteLsb)) {
        abortSequentialGrayscaleFrame();
        return false;
    }
    phase_ = plane == 0 ? Phase::Msb : Phase::Lsb;
    remaining_ = kPlaneBytes;
    return true;
}

bool Uc8179GrayscaleTransport::writeData(const uint8_t* data, size_t len) {
    if (phase_ != Phase::Msb && phase_ != Phase::Lsb) return false;
    if (!data || len == 0 || len > remaining_ || !bus_.writeData(data, len)) {
        abortSequentialGrayscaleFrame();
        return false;
    }
    remaining_ -= len;
    return true;
}

bool Uc8179GrayscaleTransport::writeCommand(uint8_t command) {
    if (command != kRefresh || phase_ != Phase::Lsb || remaining_ != 0) return false;
    if (!bus_.writeCommand(command)) {
        abortSequentialGrayscaleFrame();
        return false;
    }
    phase_ = Phase::Refreshing;
    return true;
}

bool Uc8179GrayscaleTransport::waitBusy(uint32_t timeoutMs) {
    if (!started_ || !bus_.waitBusy(timeoutMs)) return false;
    if (phase_ == Phase::Refreshing) phase_ = Phase::Idle;
    return true;
}

void Uc8179GrayscaleTransport::abortSequentialGrayscaleFrame() {
    if (phase_ == Phase::Refreshing) return;
    phase_ = Phase::Idle;
    remaining_ = 0;
}

}  // namespace amuslate::hal
