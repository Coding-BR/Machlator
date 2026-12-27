#pragma once

#include <cstdint>

namespace machlator::profiles::pathofexile {

class MenuHandover {
public:
    enum class Step { kStay, kLeave };

    Step ask(bool pointer_is_newest, bool menu_open, int64_t now_ms) {
        asked_ms_ = now_ms;
        if (!pointer_is_newest) {
            closing_ = waited_out_ = false;
            return Step::kStay;
        }
        if (menu_open) {
            if (!closing_) began_ms_ = now_ms;
            closing_ = true;
            open_ms_ = now_ms;
            return Step::kStay;
        }
        if (closing_ && now_ms - open_ms_ < kSettleMs) return Step::kStay;
        closing_ = false;
        return Step::kLeave;
    }

    bool presses_start(int64_t now_ms) const {
        const int64_t since = now_ms - began_ms_;
        return closing_ && now_ms - open_ms_ < kPressMs && since < kGiveUpMs && since % kPeriodMs < kPressMs;
    }

    bool click_waits(int64_t waited_ms, int64_t now_ms) {
        if (waited_ms >= kLongestWaitMs) waited_out_ = true;
        return !waited_out_ && now_ms - asked_ms_ < kStillAskingMs;
    }

private:
    static constexpr int64_t kPressMs = 120;
    static constexpr int64_t kPeriodMs = 400;
    static constexpr int64_t kSettleMs = 250;
    static constexpr int64_t kGiveUpMs = 1200;
    static constexpr int64_t kStillAskingMs = 100;
    static constexpr int64_t kLongestWaitMs = 1600;
    bool closing_ = false;
    bool waited_out_ = false;
    int64_t began_ms_ = 0;
    int64_t open_ms_ = 0;
    int64_t asked_ms_ = -kStillAskingMs;
};

}  // namespace machlator::profiles::pathofexile
