#include "amuslate/h2_sign_in_screen.h"

namespace amuslate {

H2SignInScreen::~H2SignInScreen() {
    cancel();
}

Status H2SignInScreen::begin(std::string_view email) {
    if (active() || email.empty() || email.size() > 254) return Status::BadArg;
    const auto result = startup_.requestEmailCode(auth_, email);
    if (result == Status::Ok) email_.assign(email);
    return result;
}

void H2SignInScreen::clearCode() {
    volatile char* bytes = code_.data();
    for (size_t i = 0; i < code_.size(); ++i) bytes[i] = 0;
    digitCount_ = 0;
}

void H2SignInScreen::cancel() {
    clearCode();
    email_.clear();
    renderedCount_.reset();
}

DisplayResult H2SignInScreen::render(hal::DisplayHal& display) const {
    if (!active()) return DisplayResult::InvalidState;
    return renderH2SignInKeypad(display, digitCount_);
}

std::optional<BootReport> H2SignInScreen::onTouch(const TouchEvent& event, const RtcResume* rtc) {
    if (!active()) return std::nullopt;
    const char key = static_cast<char>(h2SignInKey(event));
    if (key >= '0' && key <= '9' && digitCount_ < code_.size()) {
        code_[digitCount_++] = key;
    } else if (key == static_cast<char>(H2SignInKey::Back) && digitCount_ != 0) {
        volatile char* bytes = code_.data();
        bytes[--digitCount_] = 0;
    } else if (key == static_cast<char>(H2SignInKey::Submit)) {
        if (digitCount_ < 6) {
            BootReport report;
            report.code = Status::BadArg;
            return report;
        }
        std::string submitted(code_.data(), digitCount_);
        clearCode();
        auto report = startup_.submitEmailCode(auth_, email_, submitted, rtc);
        if (report.canPlay) cancel();
        return report;
    }
    return std::nullopt;
}

H2SignInPollResult H2SignInScreen::poll(hal::DisplayHal& display, hal::TouchHal& touch,
                                       const RtcResume* rtc) {
    H2SignInPollResult result;
    if (!active()) return result;

    if (renderedCount_ == digitCount_) {
        TouchEvent event;
        if (touch.poll(event)) result.boot = onTouch(event, rtc);
    }
    if (active() && renderedCount_ != digitCount_) {
        result.display = render(display);
        if (result.display == DisplayResult::Ok) renderedCount_ = digitCount_;
        else renderedCount_.reset();
    }
    return result;
}

}  // namespace amuslate
