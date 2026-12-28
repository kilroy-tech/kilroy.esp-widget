#pragma once

#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

namespace KilroyScreen {
constexpr char contentType[] = "application/vnd.kilroy.screen+json";
constexpr char payloadType[] = "kilroy-screen";
constexpr int canvasWidth = 320;
constexpr int canvasHeight = 170;
constexpr size_t maxCommands = 32;
constexpr size_t buttonCount = 4;
constexpr size_t maxLabelBytes = 10;
constexpr size_t maxSendBytes = 255;
constexpr size_t maxTextBytes = 255;
constexpr size_t jsonDocumentCapacity = 8192;

enum class Operation { Pixel, Line, FillRect, Rect, RoundRect, Circle, Ellipse, Triangle, Text, ClearScreen };
enum class Alignment { Left, Center, Right };
enum class EmbeddedResult { NotScreen, Screen, NoMemory };

struct Command {
    Operation op{};
    int x1{}, y1{}, x2{}, y2{}, x3{}, y3{};
    int width{}, height{}, radius{}, rx{}, ry{};
    uint16_t color{}, fill{}, stroke{};
    bool hasFill{}, hasStroke{};
    uint8_t size{1};
    Alignment align{Alignment::Left};
    const char *text{};
};

struct Button {
    uint8_t slot;
    bool enabled;
    const char *label;
    const char *send;
};

class Renderer {
public:
    virtual ~Renderer() = default;
    virtual void begin() = 0;
    virtual void draw(const Command &command) = 0;
    virtual void button(const Button &button) = 0;
    virtual void end() = 0;
};

// Validates the entire screen before calling the renderer. Strings passed to
// the renderer are valid only while the JSON document remains alive.
bool render(JsonObjectConst screen, Renderer &renderer, const char *&error);

// Recognizes a screen payload (or legacy screen envelope) carried as message text.
EmbeddedResult detectEmbedded(const char *text);

// Extracts a screen from a parsed text payload or legacy screen envelope.
JsonObjectConst screenObject(JsonObjectConst payload);
}
