#include "amuslate/amuslate_hal.h"
#include <algorithm>
#include <cstring>

namespace amuslate::hal {

namespace {

void getGlyph5x7(char ch, uint8_t rows[7]) noexcept {
    const uint8_t uc = static_cast<uint8_t>(ch);
    switch (uc) {
        case ' ': { const uint8_t g[7] = {0x00,0x00,0x00,0x00,0x00,0x00,0x00}; std::memcpy(rows, g, 7); break; }
        case '0': { const uint8_t g[7] = {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}; std::memcpy(rows, g, 7); break; }
        case '1': { const uint8_t g[7] = {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}; std::memcpy(rows, g, 7); break; }
        case '2': { const uint8_t g[7] = {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}; std::memcpy(rows, g, 7); break; }
        case '3': { const uint8_t g[7] = {0x1F,0x02,0x04,0x06,0x01,0x11,0x0E}; std::memcpy(rows, g, 7); break; }
        case '4': { const uint8_t g[7] = {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}; std::memcpy(rows, g, 7); break; }
        case '5': { const uint8_t g[7] = {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}; std::memcpy(rows, g, 7); break; }
        case '6': { const uint8_t g[7] = {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}; std::memcpy(rows, g, 7); break; }
        case '7': { const uint8_t g[7] = {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}; std::memcpy(rows, g, 7); break; }
        case '8': { const uint8_t g[7] = {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}; std::memcpy(rows, g, 7); break; }
        case '9': { const uint8_t g[7] = {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}; std::memcpy(rows, g, 7); break; }
        case ':': { const uint8_t g[7] = {0x00,0x04,0x04,0x00,0x04,0x04,0x00}; std::memcpy(rows, g, 7); break; }
        case '-': { const uint8_t g[7] = {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}; std::memcpy(rows, g, 7); break; }
        case '.': { const uint8_t g[7] = {0x00,0x00,0x00,0x00,0x00,0x06,0x06}; std::memcpy(rows, g, 7); break; }
        case 'A': { const uint8_t g[7] = {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}; std::memcpy(rows, g, 7); break; }
        case 'B': { const uint8_t g[7] = {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}; std::memcpy(rows, g, 7); break; }
        case 'C': { const uint8_t g[7] = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}; std::memcpy(rows, g, 7); break; }
        case 'D': { const uint8_t g[7] = {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}; std::memcpy(rows, g, 7); break; }
        case 'E': { const uint8_t g[7] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}; std::memcpy(rows, g, 7); break; }
        case 'F': { const uint8_t g[7] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}; std::memcpy(rows, g, 7); break; }
        case 'G': { const uint8_t g[7] = {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}; std::memcpy(rows, g, 7); break; }
        case 'H': { const uint8_t g[7] = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}; std::memcpy(rows, g, 7); break; }
        case 'I': { const uint8_t g[7] = {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}; std::memcpy(rows, g, 7); break; }
        case 'K': { const uint8_t g[7] = {0x11,0x12,0x14,0x18,0x14,0x12,0x11}; std::memcpy(rows, g, 7); break; }
        case 'L': { const uint8_t g[7] = {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}; std::memcpy(rows, g, 7); break; }
        case 'M': { const uint8_t g[7] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}; std::memcpy(rows, g, 7); break; }
        case 'N': { const uint8_t g[7] = {0x11,0x19,0x15,0x13,0x11,0x11,0x11}; std::memcpy(rows, g, 7); break; }
        case 'O': { const uint8_t g[7] = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}; std::memcpy(rows, g, 7); break; }
        case 'P': { const uint8_t g[7] = {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}; std::memcpy(rows, g, 7); break; }
        case 'R': { const uint8_t g[7] = {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}; std::memcpy(rows, g, 7); break; }
        case 'S': { const uint8_t g[7] = {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}; std::memcpy(rows, g, 7); break; }
        case 'T': { const uint8_t g[7] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}; std::memcpy(rows, g, 7); break; }
        case 'U': { const uint8_t g[7] = {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}; std::memcpy(rows, g, 7); break; }
        case 'a': { const uint8_t g[7] = {0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F}; std::memcpy(rows, g, 7); break; }
        case 'b': { const uint8_t g[7] = {0x10,0x10,0x16,0x19,0x11,0x11,0x1E}; std::memcpy(rows, g, 7); break; }
        case 'c': { const uint8_t g[7] = {0x00,0x00,0x0E,0x10,0x10,0x11,0x0E}; std::memcpy(rows, g, 7); break; }
        case 'd': { const uint8_t g[7] = {0x01,0x01,0x0D,0x13,0x11,0x11,0x0F}; std::memcpy(rows, g, 7); break; }
        case 'e': { const uint8_t g[7] = {0x00,0x00,0x0E,0x11,0x1F,0x10,0x0E}; std::memcpy(rows, g, 7); break; }
        case 'f': { const uint8_t g[7] = {0x06,0x09,0x08,0x1C,0x08,0x08,0x08}; std::memcpy(rows, g, 7); break; }
        case 'g': { const uint8_t g[7] = {0x00,0x0E,0x11,0x11,0x0F,0x01,0x0E}; std::memcpy(rows, g, 7); break; }
        case 'h': { const uint8_t g[7] = {0x10,0x10,0x16,0x19,0x11,0x11,0x11}; std::memcpy(rows, g, 7); break; }
        case 'i': { const uint8_t g[7] = {0x04,0x00,0x0C,0x04,0x04,0x04,0x0E}; std::memcpy(rows, g, 7); break; }
        case 'j': { const uint8_t g[7] = {0x02,0x00,0x06,0x02,0x02,0x12,0x0C}; std::memcpy(rows, g, 7); break; }
        case 'k': { const uint8_t g[7] = {0x10,0x10,0x12,0x14,0x18,0x14,0x12}; std::memcpy(rows, g, 7); break; }
        case 'l': { const uint8_t g[7] = {0x0C,0x04,0x04,0x04,0x04,0x04,0x0E}; std::memcpy(rows, g, 7); break; }
        case 'm': { const uint8_t g[7] = {0x00,0x00,0x1A,0x15,0x15,0x15,0x15}; std::memcpy(rows, g, 7); break; }
        case 'n': { const uint8_t g[7] = {0x00,0x00,0x16,0x19,0x11,0x11,0x11}; std::memcpy(rows, g, 7); break; }
        case 'o': { const uint8_t g[7] = {0x00,0x00,0x0E,0x11,0x11,0x11,0x0E}; std::memcpy(rows, g, 7); break; }
        case 'p': { const uint8_t g[7] = {0x00,0x1E,0x11,0x11,0x1E,0x10,0x10}; std::memcpy(rows, g, 7); break; }
        case 'q': { const uint8_t g[7] = {0x00,0x0F,0x11,0x11,0x0F,0x01,0x01}; std::memcpy(rows, g, 7); break; }
        case 'r': { const uint8_t g[7] = {0x00,0x00,0x16,0x19,0x10,0x10,0x10}; std::memcpy(rows, g, 7); break; }
        case 's': { const uint8_t g[7] = {0x00,0x00,0x0F,0x10,0x0E,0x01,0x1E}; std::memcpy(rows, g, 7); break; }
        case 't': { const uint8_t g[7] = {0x08,0x08,0x1C,0x08,0x08,0x09,0x06}; std::memcpy(rows, g, 7); break; }
        case 'u': { const uint8_t g[7] = {0x00,0x00,0x11,0x11,0x11,0x13,0x0D}; std::memcpy(rows, g, 7); break; }
        case 'v': { const uint8_t g[7] = {0x00,0x00,0x11,0x11,0x11,0x0A,0x04}; std::memcpy(rows, g, 7); break; }
        case 'w': { const uint8_t g[7] = {0x00,0x00,0x11,0x11,0x15,0x15,0x0A}; std::memcpy(rows, g, 7); break; }
        case 'x': { const uint8_t g[7] = {0x00,0x00,0x11,0x0A,0x04,0x0A,0x11}; std::memcpy(rows, g, 7); break; }
        case 'y': { const uint8_t g[7] = {0x00,0x11,0x11,0x11,0x0F,0x01,0x0E}; std::memcpy(rows, g, 7); break; }
        case 'z': { const uint8_t g[7] = {0x00,0x00,0x1F,0x02,0x04,0x08,0x1F}; std::memcpy(rows, g, 7); break; }
        case '@': { const uint8_t g[7] = {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E}; std::memcpy(rows, g, 7); break; }
        case '_': { const uint8_t g[7] = {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}; std::memcpy(rows, g, 7); break; }
        case '+': { const uint8_t g[7] = {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}; std::memcpy(rows, g, 7); break; }
        case '\'': { const uint8_t g[7] = {0x04,0x04,0x08,0x00,0x00,0x00,0x00}; std::memcpy(rows, g, 7); break; }
        case '!': { const uint8_t g[7] = {0x04,0x04,0x04,0x04,0x04,0x00,0x04}; std::memcpy(rows, g, 7); break; }
        case '%': { const uint8_t g[7] = {0x19,0x19,0x02,0x04,0x08,0x13,0x13}; std::memcpy(rows, g, 7); break; }
        case '=': { const uint8_t g[7] = {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}; std::memcpy(rows, g, 7); break; }
        default: {
            const uint8_t g[7] = {0x1F,0x11,0x15,0x15,0x15,0x11,0x1F};
            std::memcpy(rows, g, 7);
            break;
        }
    }
}

constexpr uint8_t kCmdPanelSetting = 0x00U;
constexpr uint8_t kCmdPowerSetting = 0x01U;
constexpr uint8_t kCmdPowerOn      = 0x04U;
constexpr uint8_t kCmdBoosterSoft  = 0x06U;
constexpr uint8_t kCmdDeepSleep    = 0x07U;
constexpr uint8_t kCmdDataStart1   = 0x10U;
constexpr uint8_t kCmdDisplayRef   = 0x12U;
constexpr uint8_t kCmdDataStart2   = 0x13U;
constexpr uint8_t kCmdPllControl   = 0x30U;
constexpr uint8_t kCmdVcomDataInt  = 0x50U;
constexpr uint8_t kCmdResolution   = 0x61U;

constexpr uint8_t kGt911AddrLow  = 0x5DU;
constexpr uint8_t kGt911AddrHigh = 0x14U;
constexpr uint16_t kGt911RegStatus = 0x814EU;
constexpr uint8_t kGt911StatusReadyBit = 0x80U;

constexpr uint8_t kDrv2605Addr        = 0x5AU;
constexpr uint8_t kDrv2605RegMode     = 0x01U;
constexpr uint8_t kDrv2605RegFeedback = 0x1AU;
constexpr uint8_t kDrv2605RegLib      = 0x03U;
constexpr uint8_t kDrv2605RegWavSeq1  = 0x04U;
constexpr uint8_t kDrv2605RegGo       = 0x0CU;
constexpr uint8_t kDrv2605LraBit      = 0x80U;
constexpr uint8_t kDrv2605LibLra      = 0x06U;

} // namespace

uint8_t Gdey075T7DisplayHal::grayTo2Bit(GrayLevel level) noexcept {
    switch (level) {
        case GrayLevel::Black:     return 0x00U;
        case GrayLevel::DarkGray:  return 0x01U;
        case GrayLevel::LightGray: return 0x02U;
        case GrayLevel::White:     return 0x03U;
        default:                   return 0x03U;
    }
}

Gdey075T7DisplayHal::Gdey075T7DisplayHal(SpiTransport* spi, DisplayPins pins) noexcept
    : spi_(spi), pins_(pins) {
    stageBuf_.fill(0xFFU);
}

DisplayResult Gdey075T7DisplayHal::init() {
    initialized_ = false;
    frameActive_ = false;
    pageMask_ = 0U;

    if (!spi_) return DisplayResult::NotInitialized;
    if (!spi_->begin(pins_.cs, pins_.dc, pins_.rst, pins_.busy)) {
        return DisplayResult::HardwareError;
    }
    spi_->hardwareReset(pins_.rst);
    if (!spi_->waitBusy(config::kDisplayInitTimeoutMs)) {
        return DisplayResult::Timeout;
    }
    if (spi_->usesSequentialGrayscalePlanes()) {
        initialized_ = spi_->initializeSequentialGrayscalePanel();
        return initialized_ ? DisplayResult::Ok : DisplayResult::HardwareError;
    }

    const uint8_t psr[2]  = {0x1FU, 0x0DU};
    const uint8_t pwr[4]  = {0x07U, 0x07U, 0x3FU, 0x3FU};
    const uint8_t btst[3] = {0x17U, 0x17U, 0x17U};
    const uint8_t pll[1]  = {0x39U};
    const uint8_t cdi[1]  = {0x17U};
    const uint8_t tres[4] = {0x03U, 0x20U, 0x01U, 0xE0U};

    if (!spi_->writeCommand(kCmdPowerSetting) || !spi_->writeData(pwr, sizeof(pwr)) ||
        !spi_->writeCommand(kCmdBoosterSoft)  || !spi_->writeData(btst, sizeof(btst)) ||
        !spi_->writeCommand(kCmdPowerOn)      || !spi_->waitBusy(config::kDisplayInitTimeoutMs) ||
        !spi_->writeCommand(kCmdPanelSetting) || !spi_->writeData(psr, sizeof(psr)) ||
        !spi_->writeCommand(kCmdResolution)   || !spi_->writeData(tres, sizeof(tres)) ||
        !spi_->writeCommand(kCmdPllControl)   || !spi_->writeData(pll, sizeof(pll)) ||
        !spi_->writeCommand(kCmdVcomDataInt)  || !spi_->writeData(cdi, sizeof(cdi))) {
        return DisplayResult::HardwareError;
    }

    initialized_ = true;
    return DisplayResult::Ok;
}

DisplayResult Gdey075T7DisplayHal::clearCanvas(GrayLevel level) {
    if (!initialized_) return DisplayResult::NotInitialized;
    const uint8_t code = grayTo2Bit(level);
    const uint8_t packedByte = static_cast<uint8_t>(
        (code << 6) | (code << 4) | (code << 2) | code);
    stageBuf_.fill(packedByte);
    return DisplayResult::Ok;
}

DisplayResult Gdey075T7DisplayHal::fillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, GrayLevel level) {
    if (!initialized_) return DisplayResult::NotInitialized;
    if (w == 0U || h == 0U) return DisplayResult::InvalidArgument;
    if (static_cast<uint32_t>(x) + w > config::kDisplayWidth ||
        static_cast<uint32_t>(y) + h > config::kPageRows) {
        return DisplayResult::OutOfBounds;
    }

    const uint8_t code = grayTo2Bit(level);
    for (uint16_t py = y; py < y + h; ++py) {
        for (uint16_t px = x; px < x + w; ++px) {
            const size_t bitOffset = (static_cast<size_t>(py) * config::kDisplayWidth + px) * 2U;
            const size_t byteIdx = bitOffset / 8U;
            const uint8_t shift = static_cast<uint8_t>(6U - (bitOffset % 8U));
            stageBuf_[byteIdx] = static_cast<uint8_t>(
                (stageBuf_[byteIdx] & ~(0x03U << shift)) | (code << shift));
        }
    }
    return DisplayResult::Ok;
}

DisplayResult Gdey075T7DisplayHal::drawPackedBitmap(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                                  uint16_t strideBytes, const uint8_t* packed2Bpp,
                                                  size_t len) {
    if (!initialized_) return DisplayResult::NotInitialized;
    if (!packed2Bpp || w == 0U || h == 0U) return DisplayResult::InvalidArgument;

    const size_t minRowBytes = (static_cast<size_t>(w) * 2U + 7U) / 8U;
    if (strideBytes < minRowBytes) return DisplayResult::InvalidArgument;
    if (len < static_cast<size_t>(strideBytes) * h) return DisplayResult::InvalidArgument;
    if (static_cast<uint32_t>(x) + w > config::kDisplayWidth ||
        static_cast<uint32_t>(y) + h > config::kPageRows) {
        return DisplayResult::OutOfBounds;
    }

    for (uint16_t row = 0U; row < h; ++row) {
        for (uint16_t col = 0U; col < w; ++col) {
            const size_t srcBit = static_cast<size_t>(row) * strideBytes * 8U + static_cast<size_t>(col) * 2U;
            const uint8_t srcByte = packed2Bpp[srcBit / 8U];
            const uint8_t shiftSrc = static_cast<uint8_t>(6U - (srcBit % 8U));
            const uint8_t code = static_cast<uint8_t>((srcByte >> shiftSrc) & 0x03U);

            const size_t dstBit = (static_cast<size_t>(y + row) * config::kDisplayWidth + (x + col)) * 2U;
            const uint8_t shiftDst = static_cast<uint8_t>(6U - (dstBit % 8U));
            stageBuf_[dstBit / 8U] = static_cast<uint8_t>(
                (stageBuf_[dstBit / 8U] & ~(0x03U << shiftDst)) | (code << shiftDst));
        }
    }
    return DisplayResult::Ok;
}

DisplayResult Gdey075T7DisplayHal::drawText(uint16_t x, uint16_t y, const char* text, GrayLevel fg, uint8_t scale) {
    if (!initialized_) return DisplayResult::NotInitialized;
    if (!text || scale == 0U || scale > 4U) return DisplayResult::InvalidArgument;
    if (x >= config::kDisplayWidth || y >= config::kPageRows) return DisplayResult::OutOfBounds;

    const uint8_t fgCode = grayTo2Bit(fg);
    const uint16_t glyphW = static_cast<uint16_t>(5U * scale);
    const uint16_t glyphH = static_cast<uint16_t>(7U * scale);
    const uint16_t advanceX = static_cast<uint16_t>(6U * scale);
    uint16_t cursorX = x;

    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (cursorX >= config::kDisplayWidth) break;
        uint8_t rows[7]{};
        getGlyph5x7(text[i], rows);

        for (uint16_t gy = 0U; gy < glyphH; ++gy) {
            const uint16_t py = static_cast<uint16_t>(y + gy);
            if (py >= config::kPageRows) break;
            const uint8_t srcRow = rows[gy / scale];

            for (uint16_t gx = 0U; gx < glyphW; ++gx) {
                const uint16_t px = static_cast<uint16_t>(cursorX + gx);
                if (px >= config::kDisplayWidth) break;
                const uint8_t colBit = static_cast<uint8_t>(4U - (gx / scale));
                if (((srcRow >> colBit) & 0x01U) != 0U) {
                    const size_t bitOffset = (static_cast<size_t>(py) * config::kDisplayWidth + px) * 2U;
                    const uint8_t shift = static_cast<uint8_t>(6U - (bitOffset % 8U));
                    stageBuf_[bitOffset / 8U] = static_cast<uint8_t>(
                        (stageBuf_[bitOffset / 8U] & ~(0x03U << shift)) | (fgCode << shift));
                }
            }
        }

        if (cursorX > config::kDisplayWidth - advanceX) break;
        cursorX = static_cast<uint16_t>(cursorX + advanceX);
    }
    return DisplayResult::Ok;
}

DisplayResult Gdey075T7DisplayHal::beginGrayscaleFrame() {
    if (!initialized_) return DisplayResult::NotInitialized;
    if (frameActive_) return DisplayResult::InvalidState;
    frameActive_ = true;
    pageMask_ = 0U;
    return DisplayResult::Ok;
}

bool Gdey075T7DisplayHal::streamPageToPanel(uint8_t pageIndex, const uint8_t* pageData2Bpp) {
    if (!spi_) return false;
    for (uint8_t plane = 0; plane < 2; ++plane) {
        if (!spi_->beginGrayscalePlanePage(pageIndex, plane) ||
            !streamPlaneRows(plane, pageData2Bpp)) return false;
    }
    return true;
}

bool Gdey075T7DisplayHal::streamPlaneRows(uint8_t plane, const uint8_t* pageData2Bpp) {
    // Logical bitplanes: MSB and LSB of each 2-bit pixel. Transport owns
    // controller-specific polarity, plane order, addressing and waveform setup.
    constexpr size_t kChunkBytes = 100U; // one 800-pixel monochrome row
    uint8_t chunk[kChunkBytes]{};
    for (size_t row = 0; row < config::kPageRows; ++row) {
        for (size_t j = 0; j < kChunkBytes; ++j) {
            uint8_t packed = 0;
            for (unsigned pixel = 0; pixel < 8; ++pixel) {
                const size_t src = row * kChunkBytes * 2U + j * 2U + pixel / 4U;
                const unsigned code = (pageData2Bpp[src] >> (6U - 2U * (pixel % 4U))) & 3U;
                packed |= static_cast<uint8_t>(((code >> (1U - plane)) & 1U) << (7U - pixel));
            }
            chunk[j] = packed;
        }
        if (!spi_->writeData(chunk, sizeof(chunk))) return false;
    }
    return true;
}

DisplayResult Gdey075T7DisplayHal::renderGrayscaleFrame(DrawGrayscalePage draw,
                                                        const void* context) {
    if (!draw) return DisplayResult::InvalidArgument;
    auto result = beginGrayscaleFrame();
    if (result != DisplayResult::Ok) return result;

    if (spi_->usesSequentialGrayscalePlanes()) {
        for (uint8_t plane = 0; plane < 2 && result == DisplayResult::Ok; ++plane) {
            if (!spi_->beginSequentialGrayscalePlane(plane)) {
                result = DisplayResult::HardwareError;
                break;
            }
            for (uint8_t page = 0; page < config::kExpectedGrayscalePages; ++page) {
                result = draw(*this, page, context);
                if (result != DisplayResult::Ok) break;
                if (!streamPlaneRows(plane, stageBuf_.data())) {
                    result = DisplayResult::HardwareError;
                    break;
                }
            }
        }
        if (result == DisplayResult::Ok) {
            pageMask_ = static_cast<uint8_t>((1U << config::kExpectedGrayscalePages) - 1U);
        }
    } else {
        for (uint8_t page = 0; page < config::kExpectedGrayscalePages && result == DisplayResult::Ok; ++page) {
            result = draw(*this, page, context);
            if (result == DisplayResult::Ok) result = submitCanvasPage(page);
        }
    }
    if (result == DisplayResult::Ok) result = commitGrayscaleFrame();
    if (result != DisplayResult::Ok) cancelGrayscaleFrame();
    return result;
}

bool Gdey075T7DisplayHal::triggerPanelRefresh(bool fullGrayscale) {
    if (!spi_) return false;
    if (!spi_->writeCommand(kCmdDisplayRef) ||
        !spi_->waitBusy(config::kDisplayRefreshTimeoutMs)) {
        return false;
    }
    if (fullGrayscale) {
        ++fullRefreshCount_;
        partialRefreshCount_ = 0U;
    }
    return true;
}

DisplayResult Gdey075T7DisplayHal::submitGrayscalePage(uint8_t pageIndex, const uint8_t* pageData2Bpp, size_t len) {
    return submitPage(pageIndex, pageData2Bpp, len);
}

DisplayResult Gdey075T7DisplayHal::submitCanvasPage(uint8_t pageIndex) {
    return submitPage(pageIndex, stageBuf_.data(), stageBuf_.size());
}

DisplayResult Gdey075T7DisplayHal::submitPage(uint8_t pageIndex, const uint8_t* data, size_t len) {
    if (!initialized_) return DisplayResult::NotInitialized;
    if (!frameActive_) return DisplayResult::InvalidState;
    if (pageIndex >= config::kExpectedGrayscalePages) return DisplayResult::OutOfBounds;
    if (!data || len != stageBuf_.size()) return DisplayResult::InvalidArgument;

    const uint8_t bit = static_cast<uint8_t>(1U << pageIndex);
    if ((pageMask_ & bit) != 0U) {
        return DisplayResult::DuplicatePage;
    }

    if (data != stageBuf_.data()) std::memcpy(stageBuf_.data(), data, len);
    if (!streamPageToPanel(pageIndex, stageBuf_.data())) {
        frameActive_ = false;
        pageMask_ = 0U;
        return DisplayResult::HardwareError;
    }

    pageMask_ = static_cast<uint8_t>(pageMask_ | bit);
    return DisplayResult::Ok;
}

DisplayResult Gdey075T7DisplayHal::commitGrayscaleFrame() {
    if (!initialized_) return DisplayResult::NotInitialized;
    if (!frameActive_) return DisplayResult::InvalidState;

    const uint8_t fullMask = static_cast<uint8_t>((1U << config::kExpectedGrayscalePages) - 1U);
    if (pageMask_ != fullMask) {
        return DisplayResult::IncompleteFrame;
    }

    if (!triggerPanelRefresh(true)) {
        return DisplayResult::HardwareError;
    }

    frameActive_ = false;
    pageMask_ = 0U;
    return DisplayResult::Ok;
}

DisplayResult Gdey075T7DisplayHal::cancelGrayscaleFrame() {
    if (frameActive_ && spi_ && spi_->usesSequentialGrayscalePlanes()) {
        spi_->abortSequentialGrayscaleFrame();
    }
    frameActive_ = false;
    pageMask_ = 0U;
    return DisplayResult::Ok;
}

DisplayResult Gdey075T7DisplayHal::refreshFullGrayscale() {
    if (!initialized_) return DisplayResult::NotInitialized;
    if (frameActive_) return DisplayResult::InvalidState;
    if (!triggerPanelRefresh(true)) {
        return DisplayResult::HardwareError;
    }
    return DisplayResult::Ok;
}

DisplayResult Gdey075T7DisplayHal::refreshPartialMonoZone(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                                          const uint8_t* monoData, size_t len) {
    if (!initialized_) return DisplayResult::NotInitialized;
    if (!monoData || w == 0U || h == 0U) return DisplayResult::InvalidArgument;

    if (x != config::kMonoZoneX || y != config::kMonoZoneY ||
        w > config::kMonoZoneW || h > config::kMonoZoneH ||
        (x % 8U) != 0U || (w % 8U) != 0U) {
        return DisplayResult::OutOfBounds;
    }

    const size_t expectedLen = (static_cast<size_t>(w) * h) / 8U;
    if (len != expectedLen) return DisplayResult::InvalidArgument;

    if (!spi_) return DisplayResult::HardwareError;
    if (!spi_->writeCommand(kCmdDataStart2) || !spi_->writeData(monoData, len) ||
        !spi_->writeCommand(kCmdDisplayRef) || !spi_->waitBusy(config::kDisplayRefreshTimeoutMs)) {
        return DisplayResult::HardwareError;
    }

    ++partialRefreshCount_;
    if (partialRefreshCount_ >= config::kMonoZoneMaxPartialBeforeFullRefresh) {
        if (!triggerPanelRefresh(true)) {
            return DisplayResult::HardwareError;
        }
    }
    return DisplayResult::Ok;
}

Gt911TouchHal::Gt911TouchHal(I2cTransport* i2c) noexcept : i2c_(i2c) {}

bool Gt911TouchHal::init(int intPin, int rstPin) {
    initialized_ = false;
    addr_ = 0U;
    wasDown_ = false;
    if (!i2c_ || intPin < 0 || rstPin < 0 || intPin == rstPin) return false;
    intPin_ = intPin;
    rstPin_ = rstPin;

    i2c_->setPinLevel(rstPin_, false);
    i2c_->delayMs(20);
    i2c_->setPinLevel(intPin_, false);
    i2c_->delayMs(2);
    i2c_->setPinLevel(rstPin_, true);
    i2c_->delayMs(60);
    i2c_->setPinInput(intPin_);

    if (i2c_->probeAddress(kGt911AddrLow)) {
        addr_ = kGt911AddrLow;
    } else if (i2c_->probeAddress(kGt911AddrHigh)) {
        addr_ = kGt911AddrHigh;
    } else {
        return false;
    }

    uint8_t statusByte = 0U;
    if (!i2c_->readReg16(addr_, kGt911RegStatus, &statusByte, 1U)) {
        return false;
    }

    initialized_ = true;
    return true;
}

bool Gt911TouchHal::initPolling(uint8_t address) {
    initialized_ = false;
    addr_ = 0U;
    intPin_ = -1;
    rstPin_ = -1;
    wasDown_ = false;
    if (!i2c_ || (address != kGt911AddrLow && address != kGt911AddrHigh)) return false;
    uint8_t id[4]{};
    if (!i2c_->readReg16(address, 0x8140U, id, sizeof(id)) ||
        id[0] != '9' || id[1] != '1' || id[2] != '1') return false;
    const uint8_t clear = 0;
    if (!i2c_->writeReg16(address, kGt911RegStatus, &clear, 1U)) return false;
    addr_ = address;
    initialized_ = true;
    return true;
}

bool Gt911TouchHal::poll(TouchEvent& outEvent) {
    outEvent = TouchEvent{};
    if (!initialized_ || !i2c_ || addr_ == 0U) return false;

    uint8_t buf[6]{};
    if (!i2c_->readReg16(addr_, kGt911RegStatus, buf, sizeof(buf))) {
        return false;
    }

    const uint8_t status = buf[0];
    const uint8_t touchCount = static_cast<uint8_t>(status & 0x0FU);
    const bool bufferReady = (status & kGt911StatusReadyBit) != 0U;

    if (!bufferReady) {
        return false;
    }

    const uint8_t clearVal = 0x00U;
    if (touchCount > 5U) return false;
    if (!i2c_->writeReg16(addr_, kGt911RegStatus, &clearVal, 1U)) return false;

    if (touchCount > 0U) {
        const uint16_t rawX = static_cast<uint16_t>(buf[2]) | (static_cast<uint16_t>(buf[3]) << 8);
        const uint16_t rawY = static_cast<uint16_t>(buf[4]) | (static_cast<uint16_t>(buf[5]) << 8);
        const uint16_t clampedX = std::min<uint16_t>(rawX, config::kDisplayWidth - 1U);
        const uint16_t clampedY = std::min<uint16_t>(rawY, config::kDisplayHeight - 1U);

        outEvent.kind = wasDown_ ? TouchEvent::Kind::Move : TouchEvent::Kind::Press;
        outEvent.point.x = clampedX;
        outEvent.point.y = clampedY;
        outEvent.point.trackId = buf[1];
        lastPoint_ = outEvent.point;
        wasDown_ = true;
        return true;
    }

    if (wasDown_) {
        outEvent.kind = TouchEvent::Kind::Release;
        outEvent.point = lastPoint_;
        wasDown_ = false;
        return true;
    }

    return false;
}

bool Gt911TouchHal::prepareWake(int intPin) {
    if (!initialized_ || !i2c_ || intPin < 0) return false;
    i2c_->setPinInput(intPin);
    return true;
}

Drv2605LHapticHal::Drv2605LHapticHal(I2cTransport* i2c) noexcept : i2c_(i2c) {}

bool Drv2605LHapticHal::init() {
    initialized_ = false;
    if (!i2c_) return false;
    if (!i2c_->probeAddress(kDrv2605Addr)) return false;

    const uint8_t lraFeedback = kDrv2605LraBit | 0x36U;
    const uint8_t activeMode = 0x00U;
    const uint8_t libVal = kDrv2605LibLra;

    if (!i2c_->writeReg(kDrv2605Addr, kDrv2605RegFeedback, &lraFeedback, 1U) ||
        !i2c_->writeReg(kDrv2605Addr, kDrv2605RegLib, &libVal, 1U) ||
        !i2c_->writeReg(kDrv2605Addr, kDrv2605RegMode, &activeMode, 1U)) {
        return false;
    }

    initialized_ = true;
    return true;
}

bool Drv2605LHapticHal::playEffect(uint8_t effectId, uint32_t cueHash, bool isLostDeviceRecovery) {
    if (isLostDeviceRecovery) return false;
    if (!enabled_ || !initialized_ || !i2c_) return false;
    if (effectId == 0U || effectId > 123U) return false;

    if (hasLastCue_ && lastCueHash_ == cueHash) {
        return true;
    }

    const uint8_t seq[2] = {effectId, 0x00U};
    const uint8_t goCmd = 0x01U;
    if (!i2c_->writeReg(kDrv2605Addr, kDrv2605RegWavSeq1, seq, sizeof(seq)) ||
        !i2c_->writeReg(kDrv2605Addr, kDrv2605RegGo, &goCmd, 1U)) {
        return false;
    }

    lastCueHash_ = cueHash;
    hasLastCue_ = true;
    return true;
}

Esp32PowerHal::Esp32PowerHal(AdcDriver* adc, SleepDriver* sleep) noexcept
    : adc_(adc), sleep_(sleep) {}

bool Esp32PowerHal::configureAdc(const AdcConfig& cfg) {
    adcConfigured_ = false;
    if (!adc_) return false;
    if (cfg.pin != config::kPinBatteryAdc) return false;
    if (!cfg.calibrated || cfg.dividerRatio <= 0.0f || cfg.vrefMv == 0U) return false;
    if (!adc_->configure(cfg)) return false;

    adcCfg_ = cfg;
    adcConfigured_ = true;
    return true;
}

BatteryReading Esp32PowerHal::readBattery(uint32_t nowMs) const {
    BatteryReading out{};
    out.timestampMs = nowMs;
    out.valid = false;
    out.calibrationValid = false;
    out.charging = false;

    if (!adcConfigured_ || !adc_ || !adcCfg_.calibrated || adcCfg_.dividerRatio <= 0.0f) {
        return out;
    }

    const int raw = adc_->readRaw(adcCfg_.pin);
    out.rawAdc = static_cast<int16_t>(raw);
    if (raw < static_cast<int>(config::kBatteryAdcMinRaw) ||
        raw > static_cast<int>(config::kBatteryAdcMaxRaw)) {
        return out;
    }

    const float pinMv = (static_cast<float>(raw) * static_cast<float>(adcCfg_.vrefMv)) / 4095.0f;
    out.millivolts = static_cast<uint16_t>(pinMv * adcCfg_.dividerRatio);
    out.calibrationValid = true;
    out.valid = true;
    return out;
}

bool Esp32PowerHal::configureWakeSources(const WakeConfig& wakeCfg) {
    wakeConfigured_ = false;
    if (!sleep_) return false;
    if (!wakeCfg.touchWakeEnabled && !wakeCfg.timerWakeEnabled) return false;
    if (wakeCfg.timerWakeEnabled && wakeCfg.sleepDurationUs == 0ULL) return false;
    if (!sleep_->applyWakeConfig(wakeCfg)) return false;

    lastWakeCfg_ = wakeCfg;
    wakeConfigured_ = true;
    return true;
}

bool Esp32PowerHal::enterDeepSleep(const WakeConfig& wakeCfg, bool persistenceBarrierOk, bool txBarrierOk) {
    if (!persistenceBarrierOk || !txBarrierOk) return false;
    if (!configureWakeSources(wakeCfg)) return false;
    if (!sleep_) return false;
    return sleep_->deepSleepNow();
}

} // namespace amuslate::hal
