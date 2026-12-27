#include "../src/JsonFrames.h"

#include <cassert>
#include <cstring>
#include <string>
#include <vector>

struct Capture {
    std::vector<std::string> frames;
    int overflows = 0;
};

static void frame(void *context, char *data) {
    static_cast<Capture *>(context)->frames.emplace_back(data);
}

static void overflow(void *context) {
    ++static_cast<Capture *>(context)->overflows;
}

static void send(JsonFrames &parser, Capture &capture, const std::string &data) {
    parser.push(reinterpret_cast<const uint8_t *>(data.data()), data.size(),
                frame, overflow, &capture);
}

int main() {
    JsonFrames parser;
    Capture capture;
    send(parser, capture, "{\"from\":\"a\",\"args\":[{\"text\":\"{one");
    assert(capture.frames.empty());
    send(parser, capture, "} \\\"two\\\"\"}]}{\"from\":\"b\"}");
    assert(capture.frames.size() == 2);
    assert(capture.frames[0] == "{\"from\":\"a\",\"args\":[{\"text\":\"{one} \\\"two\\\"\"}]}");
    assert(capture.frames[1] == "{\"from\":\"b\"}");

    const std::string prefix = "{\"text\":\"";
    const std::string suffix = "\"}";
    std::string largest = prefix + std::string(JsonFrames::maxFrameSize - prefix.size() - suffix.size(), 'x') + suffix;
    assert(largest.size() == JsonFrames::maxFrameSize);
    send(parser, capture, largest);
    assert(capture.frames.back() == largest && capture.overflows == 0);

    send(parser, capture, prefix + std::string(JsonFrames::maxFrameSize, 'x'));
    assert(capture.overflows == 1);
    send(parser, capture, suffix + "{\"ok\":true}");
    assert(capture.overflows == 1);
    assert(capture.frames.size() == 4 && capture.frames[3] == "{\"ok\":true}");

    send(parser, capture, "{\"unfinished\":");
    parser.reset();
    send(parser, capture, "{\"new\":1}");
    assert(capture.frames.size() == 5 && capture.frames[4] == "{\"new\":1}");
}
