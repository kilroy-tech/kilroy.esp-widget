#include "../lib/KilroyESP/src/KilroyESP.h"
#include "../lib/KilroyScreen/src/KilroyScreen.h"
#include "../src/MessageEncoder.h"

#include <cassert>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

class Device : public KilroyESP::Capabilities, public KilroyScreen::Renderer {
public:
    int screens = 0;
    int texts = 0;
    std::string lastText;
    bool display(JsonObjectConst screen, const char *&error) override {
        return KilroyScreen::render(screen, *this, error);
    }
    bool text(const char *message, const char *&) override {
        ++texts;
        lastText = message;
        return true;
    }
    bool status(JsonDocument &state, const char *&) override {
        state["display"] = true;
        state.createNestedArray("sensors").add("temperature");
        return true;
    }
    bool sensor(const char *name, JsonDocument &state, const char *&error) override {
        if (strcmp(name, "temperature") != 0) {
            error = "Unknown sensor";
            return false;
        }
        state["sensor"] = name;
        state["value"] = 23.4;
        state["unit"] = "C";
        return true;
    }
    bool acknowledge(const char *eventId, const char *&error) override {
        if (strcmp(eventId, "b-1") == 0) return true;
        error = "No matching pending event";
        return false;
    }
    void begin() override { ++screens; }
    void draw(const KilroyScreen::Command &command) override {
        if (command.op == KilroyScreen::Operation::Text) lastText = command.text;
    }
    void button(const KilroyScreen::Button &) override {}
    void end() override {}
};

class Headless : public KilroyESP::Capabilities {
public:
    bool status(JsonDocument &state, const char *&) override {
        state["display"] = false;
        state.createNestedArray("sensors");
        return true;
    }
};

int main() {
    Device device;
    const char *error = nullptr;
    char output[KilroyESP::outputCapacity];
    auto run = [&](std::string text, KilroyESP::Capabilities &capabilities) {
        KilroyESP::Command command;
        assert(KilroyESP::parse(text.data(), "kitchen", command) == KilroyESP::ParseResult::Addressed);
        return KilroyESP::execute(command, "kitchen", capabilities, output, sizeof(output), error);
    };
    for (std::string text : {"hello", R"({"type":"kilroy-screen","version":1})",
                            "/ww.esp.status bedroom", "/ww.rp.status kitchen",
                            "/ww.esp.results {\"id\":\"kitchen\",\"status\":\"OK\"}",
                            "/wa /ww.esp.results {}", "/wa /wa /ww.esp.status kitchen",
                            "/ww.esp.status *", "/ww.esp.text bedroom Ignore this"}) {
        KilroyESP::Command command;
        assert(KilroyESP::parse(text.data(), "kitchen", command) == KilroyESP::ParseResult::Ignored);
    }

    const std::string screen = R"({"version":1,"draw":[{"op":"text","x":0,"y":0,"text":"Hello } \"local\"","color":"#FFFFFF"}]})";
    assert(run("/wa /ww.esp.display KITCHEN " + screen + " local", device) == KilroyESP::Outcome::Success);
    assert(device.screens == 1 && device.lastText == "Hello } \"local\"");
    assert(strncmp(output, "/ww.esp.results ", 16) == 0);
    DynamicJsonDocument result(2048);
    assert(!deserializeJson(result, output + strlen("/ww.esp.results ")));
    assert(strcmp(result["id"], "kitchen") == 0);
    assert(strcmp(result["status"], "OK") == 0);
    assert(strcmp(result["msg"], "Display updated") == 0);

    char envelope[3048];
    assert(buildMessage(envelope, sizeof(envelope), "kitchen", output, 1700000000));
    assert(!deserializeJson(result, envelope));
    assert(strcmp(result["args"][0]["type"], "text/plain") == 0);
    assert(strcmp(result["args"][0]["text"], output) == 0);

    assert(run("/ww.esp.display kitchen " + screen, device) == KilroyESP::Outcome::Success);
    assert(device.screens == 2);
    assert(strncmp(output, "/wa /ww.esp.results ", 19) == 0);
    assert(run("/wa /ww.esp.text KITCHEN Price: $97,420  \"quoted\"\nKeep it local", device)
           == KilroyESP::Outcome::Success);
    assert(device.texts == 1 && device.lastText == "Price: $97,420  \"quoted\"\nKeep it local");
    assert(!deserializeJson(result, output + strlen("/wa /ww.esp.results ")));
    assert(strcmp(result["status"], "OK") == 0 && strcmp(result["msg"], "Text displayed") == 0);
    assert(run("/ww.esp.text kitchen --local This is literal JSON: {broken} local", device)
           == KilroyESP::Outcome::Success);
    assert(device.lastText == "This is literal JSON: {broken} local");
    assert(strncmp(output, "/ww.esp.results ", 16) == 0);
    assert(run("/ww.esp.text kitchen --locality is not an option", device) == KilroyESP::Outcome::Success);
    assert(device.lastText == "--locality is not an option");
    assert(strncmp(output, "/wa /ww.esp.results ", 19) == 0);
    for (const char *empty : {"/ww.esp.text kitchen", "/ww.esp.text kitchen \t\n",
                              "/ww.esp.text kitchen --local \t"}) {
        assert(run(empty, device) == KilroyESP::Outcome::Failure);
        assert(error && device.texts == 3);
    }
    for (const std::string &bad : {
            std::string("/ww.esp.display kitchen ") + screen + " junk",
            std::string("/ww.esp.display kitchen ") + screen + "{}",
            std::string("/ww.esp.display kitchen {\"version\":1,}"),
            std::string("/ww.esp.display kitchen {\"version\":1"),
            std::string("/ww.esp.display kitchen {\"version\":2}"),
            std::string("/ww.esp.display kitchen {\"version\":1,\"draw\":[{\"op\":\"bad\"}]}"),
            std::string("/ww.esp.status kitchen junk"),
            std::string("/ww.esp.sensor kitchen"),
            std::string("/ww.esp.unsupported kitchen")}) {
        assert(run(bad, device) == KilroyESP::Outcome::Failure);
        assert(error && device.screens == 2);
        assert(!deserializeJson(result, output + strlen("/wa /ww.esp.results ")));
        assert(strcmp(result["status"], "ERR") == 0);
    }

    assert(run("/ww.esp.sensor kitchen temperature", device) == KilroyESP::Outcome::Success);
    assert(!deserializeJson(result, output + strlen("/wa /ww.esp.results ")));
    DynamicJsonDocument reading(256);
    assert(!deserializeJson(reading, result["msg"].as<const char *>()));
    assert(std::fabs(reading["value"].as<double>() - 23.4) < 0.000001);
    assert(strcmp(reading["sensor"], "temperature") == 0);
    assert(run("/ww.esp.sensor kitchen missing", device) == KilroyESP::Outcome::Failure);
    assert(run("/ww.esp.status kitchen", device) == KilroyESP::Outcome::Success);
    assert(run("/ww.esp.help", device) == KilroyESP::Outcome::Success);
    assert(run("/ww.esp.help local", device) == KilroyESP::Outcome::Success);
    assert(strncmp(output, "/ww.esp.results ", 16) == 0);
    assert(run("/ww.esp.ack kitchen b-1", device) == KilroyESP::Outcome::Acknowledged);
    assert(!output[0]);
    assert(run("/ww.esp.ack kitchen stale", device) == KilroyESP::Outcome::AckRejected);
    assert(error && !output[0]);
    assert(run("/ww.esp.ack kitchen", device) == KilroyESP::Outcome::AckRejected);
    assert(!output[0]);
    std::string statusCommand = "/ww.esp.status kitchen";
    KilroyESP::Command command;
    assert(KilroyESP::parse(statusCommand.data(), "kitchen", command) == KilroyESP::ParseResult::Addressed);
    char smallResult[100];
    assert(KilroyESP::execute(command, "kitchen", device, smallResult, sizeof(smallResult), error)
           == KilroyESP::Outcome::Failure);
    assert(!deserializeJson(result, smallResult + strlen("/wa /ww.esp.results ")));
    assert(strcmp(result["status"], "ERR") == 0);
    char tinyResult[8];
    assert(KilroyESP::execute(command, "kitchen", device, tinyResult, sizeof(tinyResult), error)
           == KilroyESP::Outcome::OutputError);
    assert(!tinyResult[0]);

    Headless headless;
    assert(run("/ww.esp.text kitchen Hello", headless) == KilroyESP::Outcome::Failure);
    assert(strcmp(error, "Text display is not supported") == 0);
    assert(run("/ww.esp.display kitchen " + screen, headless) == KilroyESP::Outcome::Failure);
    assert(strcmp(error, "Display is not supported") == 0);
    assert(run("/ww.esp.sensor kitchen temperature", headless) == KilroyESP::Outcome::Failure);
    assert(run("/ww.esp.status kitchen", headless) == KilroyESP::Outcome::Success);
    assert(!deserializeJson(result, output + strlen("/wa /ww.esp.results ")));
    assert(!deserializeJson(reading, result["msg"].as<const char *>()));
    assert(reading["display"] == false && reading["sensors"].size() == 0);

    char tiny[8];

    char expanded[256];
    assert(KilroyESP::expandTask(expanded, sizeof(expanded),
        "/wa Settings for {{id}} at {{ip}}: {{settings_url}} ({{id}})", "kitchen",
        "192.168.1.10", "http://192.168.1.10/", error));
    assert(strcmp(expanded, "/wa Settings for kitchen at 192.168.1.10: http://192.168.1.10/ (kitchen)") == 0);
    assert(buildMessage(envelope, sizeof(envelope), "kitchen", expanded, 1700000000));
    assert(!deserializeJson(result, envelope));
    assert(strcmp(result["args"][0]["text"], expanded) == 0);
    for (const char *literal : {"  /wa weather  \n", "/ww.rp.pause kitchen", "plain text", "/wa"}) {
        assert(KilroyESP::expandTask(expanded, sizeof(expanded), literal, "kitchen",
                                    "192.168.1.10", "http://192.168.1.10/", error));
        assert(strcmp(expanded, literal) == 0);
        assert(buildMessage(envelope, sizeof(envelope), "kitchen", expanded, 1700000000));
        assert(!deserializeJson(result, envelope));
        assert(strcmp(result["args"][0]["text"], literal) == 0);
    }

    assert(run(R"(/wa /ww.esp.display kitchen {"version":1,"draw":[{"op":"clearScreen"}]} local)",
               device) == KilroyESP::Outcome::Success);
    assert(strncmp(output, "/ww.esp.results ", 16) == 0);
    assert(!deserializeJson(result, output + strlen("/ww.esp.results ")));
    assert(result.size() == 3);
    assert(strcmp(result["status"], "OK") == 0);
    assert(strcmp(result["msg"], "Display updated") == 0);
    assert(KilroyESP::expandTask(expanded, sizeof(expanded), "No tokens", "kitchen",
                                "192.168.1.10", "http://192.168.1.10/", error));
    assert(strcmp(expanded, "No tokens") == 0);
    assert(!KilroyESP::expandTask(expanded, sizeof(expanded), "{{unknown}}", "kitchen",
                                 "192.168.1.10", "http://192.168.1.10/", error));
    assert(error);
    assert(!KilroyESP::expandTask(expanded, sizeof(expanded), "{{id", "kitchen",
                                 "192.168.1.10", "http://192.168.1.10/", error));
    assert(error);
    assert(!KilroyESP::expandTask(tiny, sizeof(tiny), "{{settings_url}}", "kitchen",
                                 "192.168.1.10", "http://192.168.1.10/", error));
    assert(error);
}
