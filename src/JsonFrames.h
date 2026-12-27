#pragma once

#include <stddef.h>
#include <stdint.h>

class JsonFrames {
public:
    static constexpr size_t bufferSize = 3048;
    static constexpr size_t maxFrameSize = bufferSize - 1;
    using FrameCallback = void (*)(void *, char *);
    using OverflowCallback = void (*)(void *);

    void reset() {
        length_ = 0;
        depth_ = 0;
        quoted_ = false;
        escaped_ = false;
        overflow_ = false;
    }

    void push(const uint8_t *data, size_t length, FrameCallback frame,
              OverflowCallback overflow, void *context) {
        for (size_t i = 0; i < length; ++i) {
            const char ch = static_cast<char>(data[i]);
            if (depth_ == 0) {
                if (ch != '{') continue;
                reset();
                depth_ = 1;
            } else if (quoted_) {
                if (escaped_) escaped_ = false;
                else if (ch == '\\') escaped_ = true;
                else if (ch == '"') quoted_ = false;
            } else if (ch == '"') {
                quoted_ = true;
            } else if (ch == '{') {
                ++depth_;
            } else if (ch == '}') {
                --depth_;
            }

            if (length_ < sizeof(buffer_) - 1) buffer_[length_++] = ch;
            else if (!overflow_) {
                overflow_ = true;
                overflow(context);
            }

            if (depth_ == 0) {
                if (!overflow_) {
                    buffer_[length_] = '\0';
                    frame(context, buffer_);
                }
                reset();
            }
        }
    }

private:
    char buffer_[bufferSize]{};
    size_t length_{};
    size_t depth_{};
    bool quoted_{};
    bool escaped_{};
    bool overflow_{};
};
