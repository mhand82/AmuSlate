#pragma once

#include "amuslate/h2_sign_in_keypad.h"

class KeypadDemo {
public:
    bool apply(amuslate::H2SignInKey key) {
        using amuslate::H2SignInKey;
        if (key == H2SignInKey::Back && count_ != 0) {
            --count_;
            return true;
        }
        if (key == H2SignInKey::Submit && count_ != 0) {
            count_ = 0;
            submitted_ = true;
            return true;
        }
        const auto digit = static_cast<char>(key);
        if (digit < '0' || digit > '9' || count_ == 10) return false;
        ++count_;
        submitted_ = false;
        return true;
    }

    unsigned count() const { return count_; }
    bool submitted() const { return submitted_; }

private:
    unsigned count_ = 0;
    bool submitted_ = false;
};
