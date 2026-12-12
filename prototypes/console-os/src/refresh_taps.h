#pragma once

#include <array>
#include "amuslate/amuslate_types.h"

// Only the owner task touches this queue. The panel's busy callback runs on it.
class RefreshTaps {
public:
    void selectLayout(unsigned layout) {
        if (layout == layout_) return;
        layout_ = layout;
        presses_.fill({});
        head_ = 0;
        count_ = 0;
    }

    void push(const amuslate::TouchEvent& event, uint32_t capturedAt = 0) {
        if (count_ == presses_.size()) return;
        presses_[(head_ + count_) % presses_.size()] = {event, capturedAt};
        ++count_;
    }

    bool take(amuslate::TouchEvent& event, uint32_t* capturedAt = nullptr) {
        if (!count_) return false;
        event = presses_[head_].event;
        if (capturedAt) *capturedAt = presses_[head_].capturedAt;
        presses_[head_] = {};
        head_ = (head_ + 1) % presses_.size();
        --count_;
        return true;
    }

private:
    struct Press {
        amuslate::TouchEvent event;
        uint32_t capturedAt;
    };
    std::array<Press, 12> presses_{};
    unsigned layout_ = 0;
    size_t head_ = 0;
    size_t count_ = 0;
};
