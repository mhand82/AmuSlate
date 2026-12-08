#include "amuslate/h2_sign_in_keypad.h"

namespace amuslate {
namespace {

constexpr uint8_t kFirstKeyPage = 2;
constexpr uint16_t kLeft = 80;
constexpr uint16_t kTop = 8;
constexpr uint16_t kColumnWidth = 160;
constexpr uint16_t kKeyWidth = 144;
constexpr uint16_t kKeyHeight = 64;
constexpr size_t kMaxDigits = 10;

struct Key {
    char value;
    const char* label;
};

constexpr Key kKeys[3][4] = {
    {{'1', "1"}, {'2', "2"}, {'3', "3"}, {'4', "4"}},
    {{'5', "5"}, {'6', "6"}, {'7', "7"}, {'8', "8"}},
    {{'9', "9"}, {'0', "0"}, {'\b', "BACK"}, {'\r', "SUBMIT"}},
};

DisplayResult drawPage(hal::DisplayHal& display, uint8_t page, size_t digitCount) {
    auto result = display.clearCanvas(GrayLevel::White);
    if (result != DisplayResult::Ok) return result;
    if (page == 0) return display.drawText(kLeft, 26, "ENTER EMAIL CODE", GrayLevel::Black, 4);
    if (page == 1) {
        for (size_t digit = 0; digit < digitCount; ++digit) {
            result = display.fillRect(kLeft + digit * 22, 26, 12, 12, GrayLevel::Black);
            if (result != DisplayResult::Ok) return result;
        }
    }
    if (page < kFirstKeyPage || page >= kFirstKeyPage + 3) return DisplayResult::Ok;
    const auto& row = kKeys[page - kFirstKeyPage];
    for (uint16_t col = 0; col < 4; ++col) {
        const uint16_t x = kLeft + col * kColumnWidth;
        result = display.fillRect(x, kTop, kKeyWidth, kKeyHeight, GrayLevel::LightGray);
        if (result != DisplayResult::Ok) return result;
        result = display.drawText(x + 16, kTop + 20, row[col].label, GrayLevel::Black, 3);
        if (result != DisplayResult::Ok) return result;
    }
    return DisplayResult::Ok;
}

}  // namespace

DisplayResult renderH2SignInKeypad(hal::DisplayHal& display, size_t digitCount) {
    if (digitCount > kMaxDigits) return DisplayResult::InvalidArgument;
    auto result = display.beginGrayscaleFrame();
    if (result != DisplayResult::Ok) return result;
    for (uint8_t page = 0; page < config::kExpectedGrayscalePages; ++page) {
        result = drawPage(display, page, digitCount);
        if (result == DisplayResult::Ok) result = display.submitCanvasPage(page);
        if (result != DisplayResult::Ok) {
            display.cancelGrayscaleFrame();
            return result;
        }
    }
    result = display.commitGrayscaleFrame();
    if (result != DisplayResult::Ok) display.cancelGrayscaleFrame();
    return result;
}

H2SignInKey h2SignInKey(const TouchEvent& event) {
    if (event.kind != TouchEvent::Kind::Press || event.point.x < kLeft) return H2SignInKey::None;
    const auto page = event.point.y / config::kPageRows;
    const auto y = event.point.y % config::kPageRows;
    const auto x = event.point.x - kLeft;
    const auto col = x / kColumnWidth;
    if (page < kFirstKeyPage || page >= kFirstKeyPage + 3 || col >= 4 ||
        y < kTop || y >= kTop + kKeyHeight || x % kColumnWidth >= kKeyWidth) {
        return H2SignInKey::None;
    }
    return static_cast<H2SignInKey>(kKeys[page - kFirstKeyPage][col].value);
}

}  // namespace amuslate
