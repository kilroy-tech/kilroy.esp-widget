#include "../src/AppSettings.h"
#include "../src/ButtonLayout.h"
#include "../src/MessageEncoder.h"
#include "../src/TouchPress.h"
#include "../src/WordWrap.h"

#include <cassert>
#include <cstring>
#include <string>
#include <vector>

int main() {
    char buffer[256];
    assert(buildMessage(buffer, sizeof(buffer), "node-1", "Hello \"swarm\"", 1700000000));
    StaticJsonDocument<256> doc;
    assert(!deserializeJson(doc, buffer));
    assert(strcmp(doc["from"], "node-1") == 0);
    assert(strcmp(doc["args"][0]["username"], "node-1") == 0);
    assert(strcmp(doc["args"][0]["text"], "Hello \"swarm\"") == 0);
    assert(strcmp(doc["args"][0]["type"], "text/plain") == 0);
    assert(doc["args"][0]["timestamp"].as<int64_t>() == 1700000000);
    char small[16] = "unchanged";
    assert(!buildMessage(small, sizeof(small), "node", "message", 1700000000));
    assert(strcmp(small, "unchanged") == 0);
    assert(!buildMessage(buffer, sizeof(buffer), "node", "message", 0));
    assert(!buildMessage(nullptr, sizeof(buffer), "node", "message", 1700000000));
    assert(!buildMessage(buffer, sizeof(buffer), "", "message", 1700000000));

    AppSettings settings = defaultSettings();
    assert(validateSettings(settings));
    settings.buttons[0].title[0] = '\0';
    assert(!validateSettings(settings));
    settings.buttons[0].text[0] = '\0';
    assert(validateSettings(settings));
    settings.buttons[1].title[0] = '\n';
    assert(!validateSettings(settings));
    settings = defaultSettings();
    memset(settings.swarm, 'a', sizeof(settings.swarm));
    assert(!validateSettings(settings));
    settings = defaultSettings();
    settings.buttons[0].text[0] = '\n';
    assert(validateSettings(settings));
    settings.version = 2;
    assert(!validateSettings(settings));

    ButtonLayout layout(320, 240);
    assert(layout.hit(layout.x(0), layout.y) == 0);
    assert(layout.hit(layout.x(0) + layout.width - 1, layout.y + 35) == 0);
    assert(layout.hit(layout.x(0) + layout.width, layout.y) == -1);
    assert(layout.hit(layout.x(3) + layout.width - 1, layout.y + 35) == 3);
    assert(layout.hit(layout.x(3), layout.y + 36) == -1);

    TouchPress press;
    assert(press.update(true, 100));
    assert(!press.update(true, 150));
    assert(!press.update(false, 200));
    assert(!press.update(true, 220));
    assert(!press.update(false, 369));
    assert(!press.update(true, 370));
    assert(!press.update(false, 520));
    assert(press.update(true, 521));

    TouchPress wrap;
    assert(wrap.update(true, UINT32_MAX - 100));
    assert(!wrap.update(false, 49));
    assert(wrap.update(true, 50));

    auto lines = [](const char *text, size_t columns) {
        std::vector<std::string> result;
        assert(wrapWords(text, columns, [&](const char *line, size_t length) {
            result.emplace_back(line, length);
        }));
        return result;
    };
    assert((lines("Connected. Waiting for messages...", 25) ==
            std::vector<std::string>{"Connected. Waiting for", "messages..."}));
    assert((lines("one  two three", 7) == std::vector<std::string>{"one ", "two", "three"}));
    assert((lines("abc\n\nxyz\r\nend", 5) == std::vector<std::string>{"abc", "", "xyz", "end"}));
    assert((lines("abcdefghij", 4) == std::vector<std::string>{"abcd", "efgh", "ij"}));
    assert((lines("12345 next", 5) == std::vector<std::string>{"12345", "next"}));
    assert(lines("", 5).empty());
    assert(!wrapWords("text", 0, [](const char *, size_t) {}));
}
