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

Status H2SignInScreen::beginEmailEntry() {
    if (active()) return Status::BadArg;
    if (startup_.state() == H2ConsoleSessionState::Player) return Status::AuthRequired;
    editingEmail_ = true;
    return Status::Ok;
}

std::optional<Status> H2SignInScreen::onEmailTouch(const TouchEvent& event) {
    const char key = h2EmailKey(event);
    if (key == '\r') {
        const auto at = email_.find('@');
        if (at == email_.npos || at == 0 || at + 1 == email_.size() ||
            email_.find('@', at + 1) != email_.npos) return Status::BadArg;
        const auto status = startup_.requestEmailCode(auth_, email_);
        if (status == Status::Ok) {
            editingEmail_ = false;
            renderedCount_.reset();
        }
        return status;
    }
    if (key == '\b' && !email_.empty()) {
        email_.pop_back();
        renderedCount_.reset();
    } else if (key >= '!' && email_.size() < 254) {
        email_.push_back(key);
        renderedCount_.reset();
    }
    return std::nullopt;
}

void H2SignInScreen::clearCode() {
    volatile char* bytes = code_.data();
    for (size_t i = 0; i < code_.size(); ++i) bytes[i] = 0;
    digitCount_ = 0;
}

void H2SignInScreen::cancel() {
    clearCode();
    email_.clear();
    editingEmail_ = false;
    renderedCount_.reset();
}

DisplayResult H2SignInScreen::render(hal::DisplayHal& display) const {
    if (!active()) return DisplayResult::InvalidState;
    if (editingEmail_) return renderH2EmailKeypad(display, email_);
    return renderH2SignInKeypad(display, digitCount_);
}

bool H2SignInScreen::editKey(const TouchEvent& event) {
    if (!active()) return false;
    if (editingEmail_) {
        if (h2EmailKey(event) == '\r') return false;
        const auto length = email_.size();
        onEmailTouch(event);
        return email_.size() != length;
    }
    if (h2SignInKey(event) == H2SignInKey::Submit) return false;
    const auto count = digitCount_;
    onTouch(event);
    if (count == digitCount_) return false;
    renderedCount_.reset();
    return true;
}

DisplayResult H2SignInScreen::repaint(hal::DisplayHal& display) {
    const auto result = render(display);
    if (result == DisplayResult::Ok) renderedCount_ = digitCount_;
    else renderedCount_.reset();
    return result;
}

std::optional<BootReport> H2SignInScreen::onTouch(const TouchEvent& event, const RtcResume* rtc) {
    if (!active() || editingEmail_) return std::nullopt;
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
        if (touch.poll(event)) {
            if (editingEmail_) result.codeRequest = onEmailTouch(event);
            else result.boot = onTouch(event, rtc);
        }
    }
    if (active() && renderedCount_ != digitCount_) {
        result.display = repaint(display);
    }
    return result;
}

}  // namespace amuslate
