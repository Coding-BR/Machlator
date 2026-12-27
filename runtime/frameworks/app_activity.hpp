#pragma once

namespace machlator::frameworks {

class AppActivity {
public:
    template <typename Tell>
    void set(bool active, Tell&& tell) {
        if (active_ == active) return;
        active_ = active;
        if (active) {
            tell("applicationWillBecomeActive:", "NSApplicationWillBecomeActiveNotification");
            tell("applicationDidBecomeActive:", "NSApplicationDidBecomeActiveNotification");
        } else {
            tell("applicationWillResignActive:", "NSApplicationWillResignActiveNotification");
            tell("applicationDidResignActive:", "NSApplicationDidResignActiveNotification");
        }
    }

private:
    bool active_ = false;
};

}  // namespace machlator::frameworks
