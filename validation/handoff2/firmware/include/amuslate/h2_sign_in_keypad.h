#pragma once

#include "hardware_hal.h"

namespace amuslate {

enum class H2SignInKey : char { None = 0, Back = '\b', Submit = '\r' };

// Call on the display owner task. Only the count of entered digits is rendered.
DisplayResult renderH2SignInKeypad(hal::DisplayHal& display, size_t digitCount);
// Digits use their ASCII values. The caller owns the code buffer.
H2SignInKey h2SignInKey(const TouchEvent& event);

}  // namespace amuslate
