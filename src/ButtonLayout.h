#pragma once

#include "AppSettings.h"

struct ButtonLayout {
    int width;
    int y;

    explicit ButtonLayout(int screenWidth, int screenHeight)
        : width((screenWidth - 16 - static_cast<int>(buttonCount - 1) * 4) /
                static_cast<int>(buttonCount)),
          y(screenHeight - 44) {}

    int x(size_t index) const { return 8 + static_cast<int>(index) * (width + 4); }

    int hit(int px, int py) const {
        if (py < y || py >= y + 36) return -1;
        for (size_t i = 0; i < buttonCount; ++i)
            if (px >= x(i) && px < x(i) + width) return static_cast<int>(i);
        return -1;
    }
};
