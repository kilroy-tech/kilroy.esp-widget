#pragma once

#include <stdint.h>

class TouchPress {
public:
    bool update(bool pressed, uint32_t now) {
        if (pressed) {
            lastPressed_ = now;
            if (!held_) {
                held_ = true;
                return true;
            }
        } else if (held_ && now - lastPressed_ >= 150) {
            held_ = false;
        }
        return false;
    }

private:
    bool held_ = false;
    uint32_t lastPressed_ = 0;
};
