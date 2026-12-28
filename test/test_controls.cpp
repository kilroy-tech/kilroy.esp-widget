#include "../src/AppSettings.h"
#include "../src/ActivityIndicator.h"
#include "../src/ButtonLayout.h"
#include "../src/MessageEncoder.h"
#include "../src/TouchPress.h"
#include "../src/WifiSignal.h"
#include "../src/WifiRecovery.h"
#include "../src/WifiStartup.h"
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

    assert(wifiSignalRows(false, -50) == 0);
    assert(wifiSignalRows(true, -100) == 1);
    assert(wifiSignalRows(true, -90) == 1);
    assert(wifiSignalRows(true, -70) == 5);
    assert(wifiSignalRows(true, -50) == 10);
    assert(wifiSignalRows(true, -30) == 10);

    WifiStartup startup(100);
    using WifiAction = WifiStartup::Action;
    assert(startup.update(100, false, true) == WifiAction::Wait);
    assert(startup.update(10099, false, true) == WifiAction::Wait);
    assert(startup.update(10100, false, true) == WifiAction::Retry);
    assert(startup.update(20100, false, true) == WifiAction::Retry);
    assert(startup.update(30099, false, true) == WifiAction::Wait);
    assert(startup.update(30100, false, true) == WifiAction::TimedOut);
    assert(startup.update(30100, true, false) == WifiAction::Connected);
    WifiStartup slow(0);
    assert(slow.update(15000, false, false) == WifiAction::Wait);
    assert(slow.update(25000, true, false) == WifiAction::Connected);
    WifiStartup startupWrap(UINT32_MAX - 100);
    assert(startupWrap.update(9899, false, true) == WifiAction::Retry);
    assert(startupWrap.update(29899, false, true) == WifiAction::TimedOut);

    WifiRecovery recovery;
    using RecoveryAction = WifiRecovery::Action;
    assert(recovery.update(100, true) == RecoveryAction::Wait);
    assert(recovery.update(200, false) == RecoveryAction::Wait);
    assert(recovery.update(10199, false) == RecoveryAction::Wait);
    assert(recovery.update(10200, false) == RecoveryAction::Reconnect);
    assert(recovery.update(60199, false) == RecoveryAction::Reconnect);
    assert(recovery.update(60200, false) == RecoveryAction::Restart);
    assert(recovery.update(120200, false) == RecoveryAction::Restart);
    assert(recovery.update(120201, true) == RecoveryAction::Wait);
    assert(recovery.update(130201, false) == RecoveryAction::Wait);
    assert(recovery.update(140201, false) == RecoveryAction::Reconnect);
    WifiRecovery recoveryWrap;
    assert(recoveryWrap.update(UINT32_MAX - 100, false) == RecoveryAction::Wait);
    assert(recoveryWrap.update(9899, false) == RecoveryAction::Reconnect);
    assert(recoveryWrap.update(59899, false) == RecoveryAction::Restart);

    ActivityIndicator activity;
    assert(!activity.active() && !activity.update(100));
    activity.start(100, 1);
    assert(activity.active() && activity.frame() == 0);
    assert(!activity.update(299));
    assert(activity.update(300) && activity.frame() == 1);
    activity.start(500, 2);
    activity.stopFor(1);
    assert(activity.active());
    activity.stopFor(2);
    assert(!activity.active());
    activity.start(UINT32_MAX - 100, 3);
    assert(activity.update(99) && activity.frame() == 1);
    assert(activity.update(29899) && !activity.active());
    activity.start(100, 4);
    activity.stop();
    assert(!activity.active() && !activity.update(30100));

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
