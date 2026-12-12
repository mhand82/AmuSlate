#pragma once

#include "h2_console_startup.h"
#include "h2_sign_in_keypad.h"

#include <array>
#include <optional>

namespace amuslate {

struct H2SignInPollResult {
    DisplayResult display = DisplayResult::Ok;
    std::optional<BootReport> boot;
    std::optional<Status> codeRequest;
};

// Drive from the console owner task. The controller owns all entered digits.
class H2SignInScreen {
public:
    H2SignInScreen(H2ConsoleStartup& startup, IH2EmailCodeAuth& auth)
        : startup_(startup), auth_(auth) {}
    ~H2SignInScreen();
    H2SignInScreen(const H2SignInScreen&) = delete;
    H2SignInScreen& operator=(const H2SignInScreen&) = delete;

    Status begin(std::string_view email);
    Status beginEmailEntry();
    void cancel();
    bool active() const { return editingEmail_ || !email_.empty(); }
    bool editingEmail() const { return editingEmail_; }
    size_t digitCount() const { return digitCount_; }
    bool editKey(const TouchEvent& event);
    DisplayResult repaint(hal::DisplayHal& display);
    DisplayResult render(hal::DisplayHal& display) const;
    std::optional<BootReport> onTouch(const TouchEvent& event, const RtcResume* rtc = nullptr);
    // Poll once per owner-task iteration. Touch coordinates must use display orientation.
    H2SignInPollResult poll(hal::DisplayHal& display, hal::TouchHal& touch,
                           const RtcResume* rtc = nullptr);

private:
    void clearCode();
    std::optional<Status> onEmailTouch(const TouchEvent& event);

    H2ConsoleStartup& startup_;
    IH2EmailCodeAuth& auth_;
    std::string email_;
    std::array<char, 10> code_{};
    size_t digitCount_ = 0;
    std::optional<size_t> renderedCount_;
    bool editingEmail_ = false;
};

}  // namespace amuslate
