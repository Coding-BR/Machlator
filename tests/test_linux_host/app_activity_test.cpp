#include "app_activity.hpp"

#include <cstdio>
#include <string>
#include <vector>

using machlator::frameworks::AppActivity;

int main() {
    int failed = 0;
    AppActivity app;
    std::vector<std::string> told;
    const auto tell = [&](const char* selector, const char* name) {
        told.emplace_back(selector);
        told.emplace_back(name);
    };
    const auto expect = [&](const char* what, const std::vector<std::string>& want) {
        const bool ok = told == want;
        std::printf("%s %s\n", ok ? "ok" : "FAIL", what);
        if (!ok) ++failed;
        told.clear();
    };
    const std::vector<std::string> active = {"applicationWillBecomeActive:", "NSApplicationWillBecomeActiveNotification",
                                             "applicationDidBecomeActive:", "NSApplicationDidBecomeActiveNotification"};
    const std::vector<std::string> inactive = {"applicationWillResignActive:", "NSApplicationWillResignActiveNotification",
                                               "applicationDidResignActive:", "NSApplicationDidResignActiveNotification"};
    app.set(false, tell);
    expect("an application that never was active does not resign", {});
    app.set(true, tell);
    expect("the first key window makes the application active", active);
    app.set(true, tell);
    expect("a second key window tells nothing new", {});
    app.set(false, tell);
    expect("losing the focus resigns", inactive);
    app.set(true, tell);
    expect("the focus coming back makes it active again", active);
    std::printf("%d failed\n", failed);
    return failed != 0;
}
