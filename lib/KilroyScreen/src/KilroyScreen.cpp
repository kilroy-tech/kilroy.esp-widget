#include "KilroyScreen.h"

#include <string.h>

namespace KilroyScreen {
namespace {
bool integer(JsonObjectConst object, const char *key, int min, int max, int &out) {
    JsonVariantConst value = object[key];
    if (!value.is<int>()) return false;
    int number = value.as<int>();
    if (number < min || number > max) return false;
    out = number;
    return true;
}

bool coordinate(JsonObjectConst object, const char *x, const char *y, int &outX, int &outY) {
    return integer(object, x, -canvasWidth, 2 * canvasWidth - 1, outX) &&
           integer(object, y, -canvasHeight, 2 * canvasHeight - 1, outY);
}

bool stringValue(JsonVariantConst value, size_t maxBytes, bool asciiOnly,
                 bool multiline, bool nonempty, const char *&out) {
    if (!value.is<const char *>()) return false;
    JsonString text = value.as<JsonString>();
    out = text.c_str();
    if (!out || text.size() > maxBytes || strlen(out) != text.size() ||
        (nonempty && text.size() == 0)) return false;
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned char ch = static_cast<unsigned char>(out[i]);
        if (ch < 32 && !(multiline && (ch == '\n' || ch == '\r' || ch == '\t'))) return false;
        if (ch == 127 || (asciiOnly && ch > 126)) return false;
    }
    return true;
}

int hexDigit(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

bool color(JsonVariantConst value, uint16_t &out) {
    const char *text;
    if (!stringValue(value, 7, true, false, true, text) ||
        strlen(text) != 7 || text[0] != '#') return false;
    unsigned rgb = 0;
    for (int i = 1; i < 7; ++i) {
        int digit = hexDigit(text[i]);
        if (digit < 0) return false;
        rgb = (rgb << 4) | static_cast<unsigned>(digit);
    }
    out = static_cast<uint16_t>(((rgb >> 19) << 11) |
                                (((rgb >> 8) & 0xff) >> 2 << 5) |
                                ((rgb & 0xff) >> 3));
    return true;
}

bool shapeColors(JsonObjectConst object, Command &command) {
    command.hasFill = object.containsKey("fill");
    command.hasStroke = object.containsKey("stroke");
    return (command.hasFill || command.hasStroke) &&
           (!command.hasFill || color(object["fill"], command.fill)) &&
           (!command.hasStroke || color(object["stroke"], command.stroke));
}

bool parseCommand(JsonVariantConst value, Command &command, const char *&error) {
    if (!value.is<JsonObjectConst>()) {
        error = "drawing command must be an object";
        return false;
    }
    JsonObjectConst object = value.as<JsonObjectConst>();
    const char *op;
    if (!stringValue(object["op"], 16, true, false, true, op)) {
        error = "drawing command requires an op";
        return false;
    }

    bool valid = false;
    if (strcmp(op, "clearScreen") == 0) {
        command.op = Operation::ClearScreen;
        valid = true;
    } else if (strcmp(op, "pixel") == 0) {
        command.op = Operation::Pixel;
        valid = coordinate(object, "x", "y", command.x1, command.y1) &&
                color(object["color"], command.color);
    } else if (strcmp(op, "line") == 0) {
        command.op = Operation::Line;
        valid = coordinate(object, "x1", "y1", command.x1, command.y1) &&
                coordinate(object, "x2", "y2", command.x2, command.y2) &&
                color(object["color"], command.color);
    } else if (strcmp(op, "fillRect") == 0) {
        command.op = Operation::FillRect;
        valid = coordinate(object, "x", "y", command.x1, command.y1) &&
                integer(object, "w", 1, 2 * canvasWidth, command.width) &&
                integer(object, "h", 1, 2 * canvasHeight, command.height) &&
                color(object["color"], command.color);
    } else if (strcmp(op, "rect") == 0 || strcmp(op, "roundRect") == 0) {
        command.op = strcmp(op, "rect") == 0 ? Operation::Rect : Operation::RoundRect;
        valid = coordinate(object, "x", "y", command.x1, command.y1) &&
                integer(object, "w", 1, 2 * canvasWidth, command.width) &&
                integer(object, "h", 1, 2 * canvasHeight, command.height) &&
                shapeColors(object, command);
        if (valid && command.op == Operation::RoundRect) {
            int maxRadius = (command.width < command.height ? command.width : command.height) / 2;
            valid = integer(object, "radius", 0, maxRadius, command.radius);
        }
    } else if (strcmp(op, "circle") == 0) {
        command.op = Operation::Circle;
        valid = coordinate(object, "x", "y", command.x1, command.y1) &&
                integer(object, "radius", 0, canvasWidth, command.radius) &&
                shapeColors(object, command);
    } else if (strcmp(op, "ellipse") == 0) {
        command.op = Operation::Ellipse;
        valid = coordinate(object, "x", "y", command.x1, command.y1) &&
                integer(object, "rx", 1, canvasWidth, command.rx) &&
                integer(object, "ry", 1, canvasHeight, command.ry) &&
                shapeColors(object, command);
    } else if (strcmp(op, "triangle") == 0) {
        command.op = Operation::Triangle;
        valid = coordinate(object, "x1", "y1", command.x1, command.y1) &&
                coordinate(object, "x2", "y2", command.x2, command.y2) &&
                coordinate(object, "x3", "y3", command.x3, command.y3) &&
                shapeColors(object, command);
    } else if (strcmp(op, "text") == 0) {
        command.op = Operation::Text;
        int size = 1;
        valid = coordinate(object, "x", "y", command.x1, command.y1) &&
                stringValue(object["text"], maxTextBytes, true, false, false, command.text) &&
                color(object["color"], command.color);
        if (valid && object.containsKey("size")) valid = integer(object, "size", 1, 4, size);
        command.size = static_cast<uint8_t>(size);
        if (valid && object.containsKey("align")) {
            const char *align;
            valid = stringValue(object["align"], 6, true, false, true, align);
            if (valid) {
                if (strcmp(align, "left") == 0) command.align = Alignment::Left;
                else if (strcmp(align, "center") == 0) command.align = Alignment::Center;
                else if (strcmp(align, "right") == 0) command.align = Alignment::Right;
                else valid = false;
            }
        }
    } else {
        error = "unknown drawing operation";
        return false;
    }
    if (!valid) error = "invalid drawing command arguments";
    return valid;
}

bool process(JsonObjectConst screen, Renderer *renderer, const char *&error) {
    int version;
    if (screen.isNull() || !integer(screen, "version", 1, 1, version)) {
        error = "unsupported or missing screen version";
        return false;
    }
    if (screen.containsKey("background")) {
        error = "background is unsupported; use a fillRect command";
        return false;
    }
    JsonArrayConst drawing;
    if (screen.containsKey("draw")) {
        if (!screen["draw"].is<JsonArrayConst>()) {
            error = "draw must be an array";
            return false;
        }
        drawing = screen["draw"].as<JsonArrayConst>();
        if (drawing.size() > maxCommands) {
            error = "too many drawing commands";
            return false;
        }
    }
    JsonArrayConst buttons;
    if (screen.containsKey("buttons")) {
        if (!screen["buttons"].is<JsonArrayConst>()) {
            error = "buttons must be an array";
            return false;
        }
        buttons = screen["buttons"].as<JsonArrayConst>();
        if (buttons.size() > buttonCount) {
            error = "too many button definitions";
            return false;
        }
    }

    if (renderer) renderer->begin();
    for (JsonVariantConst value : drawing) {
        Command command{};
        if (!parseCommand(value, command, error)) return false;
        if (renderer) renderer->draw(command);
    }
    bool seen[buttonCount]{};
    for (JsonVariantConst value : buttons) {
        if (!value.is<JsonObjectConst>()) {
            error = "button definition must be an object";
            return false;
        }
        JsonObjectConst object = value.as<JsonObjectConst>();
        int slot;
        if (!integer(object, "slot", 1, static_cast<int>(buttonCount), slot) || seen[slot - 1]) {
            error = "invalid or duplicate button slot";
            return false;
        }
        seen[slot - 1] = true;
        bool enabled = true;
        if (object.containsKey("enabled")) {
            if (!object["enabled"].is<bool>()) {
                error = "button enabled must be a boolean";
                return false;
            }
            enabled = object["enabled"].as<bool>();
        }
        Button button{static_cast<uint8_t>(slot), enabled, nullptr, nullptr};
        if (enabled) {
            if (!stringValue(object["label"], maxLabelBytes, true, false, true, button.label) ||
                !stringValue(object["send"], maxSendBytes, false, true, true, button.send)) {
                error = "invalid button label or send text";
                return false;
            }
        } else if (object.containsKey("label") || object.containsKey("send")) {
            error = "disabled button cannot define label or send text";
            return false;
        }
        if (renderer) renderer->button(button);
    }
    if (renderer) renderer->end();
    return true;
}
}

bool render(JsonObjectConst screen, Renderer &renderer, const char *&error) {
    error = nullptr;
    return process(screen, nullptr, error) && process(screen, &renderer, error);
}

EmbeddedResult detectEmbedded(const char *text) {
    if (!text) return EmbeddedResult::NotScreen;
    while (*text == ' ' || *text == '\t' || *text == '\n' || *text == '\r') ++text;
    if (*text != '{') return EmbeddedResult::NotScreen;

    DynamicJsonDocument doc(jsonDocumentCapacity);
    DeserializationError error = deserializeJson(doc, text);
    if (error == DeserializationError::NoMemory) return EmbeddedResult::NoMemory;
    if (error) return EmbeddedResult::NotScreen;
    const char *payload = doc["type"] | "";
    if (strcmp(payload, payloadType) == 0) return EmbeddedResult::Screen;
    JsonObjectConst arg = doc["args"][0];
    if (!arg || !arg["text"].is<const char *>()) return EmbeddedResult::NotScreen;
    const char *type = arg["type"] | "";
    return strcmp(type, contentType) == 0 ? EmbeddedResult::Screen : EmbeddedResult::NotScreen;
}

JsonObjectConst screenObject(JsonObjectConst payload) {
    const char *type = payload["type"] | "";
    if (strcmp(type, payloadType) == 0) return payload;
    return payload["args"][0]["screen"].as<JsonObjectConst>();
}
}
