#pragma once

#include <stdint.h>

class WifiRecovery {
public:
    enum class Action { Wait, Reconnect, Restart };

    Action update(uint32_t now, bool connected) {
        if (connected) {
            offline_ = false;
            return Action::Wait;
        }
        if (!offline_) {
            offline_ = true;
            lastAttempt_ = lastRestart_ = now;
        }
        if (now - lastRestart_ >= 60000) {
            lastAttempt_ = lastRestart_ = now;
            return Action::Restart;
        }
        if (now - lastAttempt_ >= 10000) {
            lastAttempt_ = now;
            return Action::Reconnect;
        }
        return Action::Wait;
    }

private:
    bool offline_ = false;
    uint32_t lastAttempt_ = 0;
    uint32_t lastRestart_ = 0;
};
