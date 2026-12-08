#include "amuslate/h2_sign_in_keypad.h"

#include <algorithm>

namespace amuslate {
namespace {

constexpr uint8_t kFirstKeyPage = 2;
constexpr uint16_t kLeft = 80;
constexpr uint16_t kTop = 8;
constexpr uint16_t kColumnWidth = 160;
constexpr uint16_t kKeyWidth = 144;
constexpr uint16_t kKeyHeight = 64;
constexpr size_t kMaxDigits = 10;
constexpr uint16_t kEmailColumn = 76;
constexpr uint16_t kEmailLeft = 20;
constexpr uint16_t kEmailKeyWidth = 70;
constexpr char kEmailKeys[5][11] = {
    "1234567890", "qwertyuiop", "asdfghjkl@", "zxcvbnm._-",
    "+'!%=\b\r",
};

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

template <typename Draw>
DisplayResult renderFrame(hal::DisplayHal& display, Draw draw) {
    auto result = display.beginGrayscaleFrame();
    if (result != DisplayResult::Ok) return result;
    for (uint8_t page = 0; page < config::kExpectedGrayscalePages; ++page) {
        result = draw(page);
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

}  // namespace

DisplayResult renderH2SignInKeypad(hal::DisplayHal& display, size_t digitCount) {
    if (digitCount > kMaxDigits) return DisplayResult::InvalidArgument;
    return renderFrame(display, [&](uint8_t page) { return drawPage(display, page, digitCount); });
}

DisplayResult renderH2EmailKeypad(hal::DisplayHal& display, std::string_view email) {
    return renderFrame(display, [&](uint8_t page) {
        auto result = display.clearCanvas(GrayLevel::White);
        if (result != DisplayResult::Ok) return result;
        if (page == 0) {
            result = display.drawText(kEmailLeft, 10, "EMAIL ADDRESS", GrayLevel::Black, 3);
            if (result != DisplayResult::Ok) return result;
            char tail[63]{};
            const auto count = std::min(email.size(), sizeof(tail) - 1);
            if (count != 0) email.copy(tail, count, email.size() - count);
            return display.drawText(kEmailLeft, 45, tail, GrayLevel::Black, 2);
        }
        const auto& row = kEmailKeys[page - 1];
        for (uint16_t col = 0; row[col] != '\0'; ++col) {
            const uint16_t x = kEmailLeft + col * kEmailColumn;
            result = display.fillRect(x, kTop, kEmailKeyWidth, kKeyHeight, GrayLevel::LightGray);
            if (result != DisplayResult::Ok) return result;
            const char label[] = {row[col], '\0'};
            const char* text = row[col] == '\b' ? "BACK" : row[col] == '\r' ? "SEND" : label;
            result = display.drawText(x + 8, kTop + 20, text, GrayLevel::Black, 2);
            if (result != DisplayResult::Ok) return result;
        }
        return result;
    });
}

char h2EmailKey(const TouchEvent& event) {
    if (event.kind != TouchEvent::Kind::Press || event.point.x < kEmailLeft) return '\0';
    const auto page = event.point.y / config::kPageRows;
    const auto y = event.point.y % config::kPageRows;
    const auto x = event.point.x - kEmailLeft;
    const auto col = x / kEmailColumn;
    if (page < 1 || page > 5 || col >= 10 || y < kTop || y >= kTop + kKeyHeight ||
        x % kEmailColumn >= kEmailKeyWidth) return '\0';
    return kEmailKeys[page - 1][col];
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
