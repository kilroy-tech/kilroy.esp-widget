#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

constexpr size_t buttonCount = 4;
constexpr uint32_t settingsVersion = 1;

struct ButtonSettings {
    char title[11];
    char text[256];
};

struct AppSettings {
    uint32_t version;
    char node[32];
    char swarm[64];
    ButtonSettings buttons[buttonCount];
};

inline AppSettings defaultSettings() {
    AppSettings settings = {settingsVersion, "esp_swarm", "esp-test-001",
                            {{"Send 1", "Test message"}, {"Send 2", "Button 2"},
                             {"Send 3", "Button 3"}, {"Send 4", "Button 4"}}};
    return settings;
}

inline bool validField(const char *text, size_t capacity, bool multiline, bool asciiOnly) {
    const void *end = memchr(text, '\0', capacity);
    if (!end) return false;
    for (const char *p = text; p != end; ++p) {
        unsigned char c = static_cast<unsigned char>(*p);
        if (c < 32 && !(multiline && (c == '\n' || c == '\r' || c == '\t'))) return false;
        if (c == 127 || (asciiOnly && c > 126)) return false;
    }
    return true;
}

inline bool validateSettings(const AppSettings &settings) {
    if (settings.version != settingsVersion ||
        !validField(settings.node, sizeof(settings.node), false, false) || !settings.node[0] ||
        !validField(settings.swarm, sizeof(settings.swarm), false, false) || !settings.swarm[0])
        return false;
    for (const auto &button : settings.buttons) {
        if (!validField(button.title, sizeof(button.title), false, true) ||
            !validField(button.text, sizeof(button.text), true, false) ||
            (!!button.title[0] != !!button.text[0]))
            return false;
    }
    return true;
}
