#pragma once

#include <cstdint>

class TypingRedraw {
public:
    void edit(uint32_t now) {
        if (!pending_) first_ = now;
        last_ = now;
        pending_ = true;
    }
    bool ready(uint32_t now) const {
        return pending_ && (now - last_ >= 260 || now - first_ >= 850);
    }
    bool pending() const { return pending_; }
    void clear() { pending_ = false; }

private:
    uint32_t first_ = 0;
    uint32_t last_ = 0;
    bool pending_ = false;
};

constexpr unsigned interactionPartialLimit(unsigned normalLimit, bool deferFull) {
    return deferFull ? normalLimit * 2 : normalLimit;
}
