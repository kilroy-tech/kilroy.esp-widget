#pragma once

#include <stdint.h>

class ActivityIndicator {
public:
    void start(uint32_t now, uint32_t actionId) {
        started_ = now;
        actionId_ = actionId;
        frame_ = 0;
        active_ = true;
    }

    void stop() { active_ = false; }

    void stopFor(uint32_t actionId) {
        if (active_ && actionId_ == actionId) stop();
    }

    bool update(uint32_t now) {
        if (!active_) return false;
        uint32_t elapsed = now - started_;
        if (elapsed >= 30000) {
            stop();
            return true;
        }
        uint8_t frame = (elapsed / 200) % 8;
        if (frame == frame_) return false;
        frame_ = frame;
        return true;
    }

    bool active() const { return active_; }
    uint8_t frame() const { return frame_; }

private:
    uint32_t started_ = 0;
    uint32_t actionId_ = 0;
    uint8_t frame_ = 0;
    bool active_ = false;
};
