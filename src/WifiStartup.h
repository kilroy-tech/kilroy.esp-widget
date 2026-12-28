#pragma once

#include <stdint.h>

class WifiStartup {
public:
    enum class Action { Wait, Retry, Connected, TimedOut };

    explicit WifiStartup(uint32_t now) : started_(now), lastAttempt_(now) {}

    Action update(uint32_t now, bool connected, bool disconnected) {
        if (connected) return Action::Connected;
        if (now - started_ >= 30000) return Action::TimedOut;
        if (disconnected && now - lastAttempt_ >= 10000) {
            lastAttempt_ = now;
            return Action::Retry;
        }
        return Action::Wait;
    }

private:
    uint32_t started_;
    uint32_t lastAttempt_;
};
