#include "../lib/KilroyScreen/src/KilroyScreen.h"
#include "../src/JsonFrames.h"

#include <cassert>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

class TestRenderer : public KilroyScreen::Renderer {
public:
    uint16_t pixels[KilroyScreen::canvasHeight][KilroyScreen::canvasWidth]{};
    std::string labels[KilroyScreen::buttonCount];
    std::string payloads[KilroyScreen::buttonCount];
    std::vector<KilroyScreen::Operation> operations;
    std::string lastText;
    KilroyScreen::Alignment lastAlignment{};
    int begins = 0;
    int ends = 0;

    void begin() override { ++begins; }
    void draw(const KilroyScreen::Command &command) override {
        operations.push_back(command.op);
        if (command.op == KilroyScreen::Operation::ClearScreen) {
            memset(pixels, 0, sizeof(pixels));
        } else if (command.op == KilroyScreen::Operation::FillRect) {
            for (int y = command.y1; y < command.y1 + command.height; ++y)
                for (int x = command.x1; x < command.x1 + command.width; ++x)
                    pixel(x, y, command.color);
        } else if (command.op == KilroyScreen::Operation::Pixel) {
            pixel(command.x1, command.y1, command.color);
        } else if (command.op == KilroyScreen::Operation::Text) {
            lastText = command.text;
            lastAlignment = command.align;
        }
    }
    void button(const KilroyScreen::Button &button) override {
        size_t index = button.slot - 1;
        labels[index] = button.enabled ? button.label : "";
        payloads[index] = button.enabled ? button.send : "";
    }
    void end() override { ++ends; }

private:
    void pixel(int x, int y, uint16_t color) {
        if (x >= 0 && x < KilroyScreen::canvasWidth && y >= 0 && y < KilroyScreen::canvasHeight)
            pixels[y][x] = color;
    }
};

bool apply(const std::string &json, TestRenderer &renderer, const char *&error) {
    DynamicJsonDocument doc(8192);
    assert(!deserializeJson(doc, json.c_str()));
    return KilroyScreen::render(doc.as<JsonObjectConst>(), renderer, error);
}

struct ExampleContext {
    TestRenderer *renderer;
    size_t frames;
};

void onExample(void *context, char *frame) {
    auto &example = *static_cast<ExampleContext *>(context);
    DynamicJsonDocument doc(8192);
    assert(!deserializeJson(doc, frame));
    JsonObjectConst arg = doc["args"][0];
    assert(strcmp(arg["type"], "text/plain") == 0);
    assert(arg["text"].is<const char *>());
    const char *text = arg["text"];
    DynamicJsonDocument screenDoc(8192);
    assert(!deserializeJson(screenDoc, text));
    const char *error = nullptr;
    assert(KilroyScreen::render(screenDoc.as<JsonObjectConst>(),
                                *example.renderer, error));
    ++example.frames;
}

void onExampleOverflow(void *) { assert(false); }

int main() {
    TestRenderer renderer;
    const char *error = nullptr;

    assert(KilroyScreen::detectEmbedded("ordinary text") == KilroyScreen::EmbeddedResult::NotScreen);
    assert(KilroyScreen::detectEmbedded("{\"status\":\"ok\"}") == KilroyScreen::EmbeddedResult::NotScreen);
    assert(KilroyScreen::detectEmbedded("{\"version\":1,\"draw\":[]}") == KilroyScreen::EmbeddedResult::NotScreen);
    assert(KilroyScreen::detectEmbedded("{\"args\":[{\"type\":\"application/vnd.kilroy.screen+json\"}]}")
           == KilroyScreen::EmbeddedResult::NotScreen);
    assert(KilroyScreen::detectEmbedded("{broken json") == KilroyScreen::EmbeddedResult::NotScreen);
    assert(KilroyScreen::detectEmbedded(" \n{\"type\":\"kilroy-screen\",\"version\":1,\"draw\":[]}")
           == KilroyScreen::EmbeddedResult::Screen);
    assert(KilroyScreen::detectEmbedded("{\"type\":\"kilroy-screen\",\"version\":2}")
           == KilroyScreen::EmbeddedResult::Screen);

    const char *legacy = R"({"args":[{"type":"application/vnd.kilroy.screen+json",
        "text":"fallback","screen":{"version":1,"draw":[]}}]})";
    assert(KilroyScreen::detectEmbedded(legacy) == KilroyScreen::EmbeddedResult::Screen);
    DynamicJsonDocument legacyDoc(8192);
    assert(!deserializeJson(legacyDoc, legacy));
    assert(KilroyScreen::render(KilroyScreen::screenObject(legacyDoc.as<JsonObjectConst>()), renderer, error));

    assert(apply(R"({
        "version":1,
        "draw":[
            {"op":"fillRect","x":0,"y":0,"w":320,"h":152,"color":"#000000"},
            {"op":"pixel","x":5,"y":6,"color":"#ff0000"}
        ],
        "buttons":[{"slot":1,"label":"Refresh","send":"/wa weather"}]
    })", renderer, error));
    assert(renderer.pixels[6][5] == 0xf800);
    assert(renderer.labels[0] == "Refresh");
    assert(renderer.payloads[0] == "/wa weather");

    assert(apply(R"({
        "version":1,
        "draw":[{"op":"pixel","x":6,"y":6,"color":"#00FF00"}],
        "buttons":[{"slot":2,"enabled":false}]
    })", renderer, error));
    assert(renderer.pixels[6][5] == 0xf800);
    assert(renderer.pixels[6][6] == 0x07e0);
    assert(renderer.labels[0] == "Refresh");
    assert(renderer.labels[1].empty());

    assert(apply(R"({
        "version":1,
        "draw":[
            {"op":"line","x1":0,"y1":0,"x2":319,"y2":151,"color":"#FFFFFF"},
            {"op":"rect","x":1,"y":2,"w":3,"h":4,"fill":"#0000FF","stroke":"#FFFFFF"},
            {"op":"roundRect","x":1,"y":2,"w":10,"h":8,"radius":4,"stroke":"#FFFFFF"},
            {"op":"circle","x":10,"y":10,"radius":3,"fill":"#FFFFFF"},
            {"op":"ellipse","x":10,"y":10,"rx":3,"ry":2,"stroke":"#FFFFFF"},
            {"op":"triangle","x1":0,"y1":0,"x2":2,"y2":4,"x3":5,"y3":1,"fill":"#FFFFFF"},
            {"op":"text","x":160,"y":12,"text":"Hello","size":2,"align":"center","color":"#FFFFFF"}
        ]
    })", renderer, error));
    assert(renderer.lastText == "Hello");
    assert(renderer.lastAlignment == KilroyScreen::Alignment::Center);
    assert(renderer.operations.size() == 10);

    TestRenderer expanded;
    assert(KilroyScreen::canvasHeight >= 170);
    assert(apply(R"({"version":1,"draw":[
        {"op":"fillRect","x":0,"y":152,"w":320,"h":18,"color":"#FFFFFF"},
        {"op":"pixel","x":0,"y":170,"color":"#FF0000"}
    ]})", expanded, error));
    assert(expanded.pixels[152][0] == 0xffff);
    assert(expanded.pixels[169][319] == 0xffff);
    assert(!apply(R"({"version":1,"draw":[
        {"op":"pixel","x":0,"y":340,"color":"#FFFFFF"}
    ]})", expanded, error));

    assert(apply(R"({"version":1,"draw":[
        {"op":"fillRect","x":0,"y":0,"w":320,"h":170,"color":"#FFFFFF"}
    ],"buttons":[{"slot":1,"label":"Keep","send":"/wa keep"}]})", expanded, error));
    assert(apply(R"({"version":1,"draw":[{"op":"clearScreen"}]})", expanded, error));
    for (const auto &row : expanded.pixels)
        for (auto pixel : row) assert(pixel == 0);
    assert(expanded.labels[0] == "Keep" && expanded.payloads[0] == "/wa keep");
    assert(apply(R"({"version":1,"draw":[
        {"op":"pixel","x":0,"y":0,"color":"#FFFFFF"},
        {"op":"clearScreen"},
        {"op":"pixel","x":319,"y":169,"color":"#00FF00"}
    ]})", expanded, error));
    assert(expanded.pixels[0][0] == 0 && expanded.pixels[169][319] == 0x07e0);
    int beforeInvalidClear = expanded.begins;
    assert(!apply(R"({"version":1,"draw":[
        {"op":"clearScreen"},{"op":"unknown"}
    ],"buttons":[{"slot":1,"enabled":false}]})", expanded, error));
    assert(expanded.begins == beforeInvalidClear && expanded.pixels[169][319] == 0x07e0);
    assert(expanded.labels[0] == "Keep");
    assert(!apply(R"({"version":1,"draw":[{"op":"clearScreen"}],
        "buttons":[{"slot":5,"enabled":false}]})", expanded, error));
    assert(expanded.begins == beforeInvalidClear && expanded.pixels[169][319] == 0x07e0);
    assert(apply(R"({"version":1,"draw":[
        {"op":"clearScreen"},{"op":"pixel","x":1,"y":1,"color":"#FFFFFF"},{"op":"clearScreen"}
    ],"buttons":[{"slot":1,"label":"New","send":"/wa new"}]})", expanded, error));
    assert(expanded.pixels[1][1] == 0 && expanded.labels[0] == "New");
    assert(expanded.payloads[0] == "/wa new");
    std::string clears = R"({"version":1,"draw":[{"op":"clearScreen"})";
    for (size_t i = 1; i < KilroyScreen::maxCommands; ++i) clears += R"(,{"op":"clearScreen"})";
    assert(apply(clears + "]}", expanded, error));
    beforeInvalidClear = expanded.begins;
    assert(!apply(clears + R"(,{"op":"clearScreen"}]})", expanded, error));
    assert(expanded.begins == beforeInvalidClear);

    const int begins = renderer.begins;
    const size_t operations = renderer.operations.size();
    assert(!apply(R"({"version":1,"draw":[
        {"op":"pixel","x":1,"y":2,"color":"#FFFFFF"},
        {"op":"circle","x":5,"y":5,"radius":2,"fill":"#XYZXYZ"}
    ]})", renderer, error));
    assert(error && renderer.begins == begins && renderer.operations.size() == operations);
    assert(!apply(R"({"version":1,"buttons":[
        {"slot":1,"label":"New","send":"hello"},{"slot":1,"enabled":false}
    ]})", renderer, error));
    assert(renderer.labels[0] == "Refresh" && renderer.begins == begins);
    assert(!apply(R"({"version":1,"background":"#000000"})", renderer, error));
    assert(!apply(R"({"version":2,"draw":[]})", renderer, error));
    assert(!apply(R"({"version":1,"draw":[{"op":"pixel","x":640,"y":0,"color":"#FFFFFF"}]})", renderer, error));
    assert(!apply(R"({"version":1,"buttons":[{"slot":1,"label":"Hi","send":"\u0000bad"}]})", renderer, error));
    assert(!apply(R"({"version":1,"draw":[{"op":"text","x":0,"y":0,"text":"Hi\nThere","color":"#FFFFFF"}]})", renderer, error));
    assert(!apply(R"({"version":1,"draw":[{"op":"pixel","x":1.5,"y":0,"color":"#FFFFFF"}]})", renderer, error));
    assert(!apply(R"({"version":1,"buttons":[{"slot":1,"label":"12345678901","send":"x"}]})", renderer, error));
    std::string longSend(256, 'x');
    assert(!apply(R"({"version":1,"buttons":[{"slot":1,"label":"Send","send":")" +
                  longSend + R"("}]})", renderer, error));
    assert(renderer.begins == begins);

    assert(apply(R"({"version":1,"draw":[
        {"op":"fillRect","x":-2,"y":-2,"w":4,"h":4,"color":"#102030"}
    ]})", renderer, error));
    assert(renderer.pixels[0][0] == 0x1106);
    assert(renderer.pixels[6][5] == 0xf800);

    std::string many = R"({"version":1,"draw":[)";
    for (size_t i = 0; i < KilroyScreen::maxCommands; ++i) {
        if (i) many += ',';
        many += R"({"op":"pixel","x":1,"y":1,"color":"#FFFFFF"})";
    }
    std::string valid = many + "]}";
    assert(valid.size() < JsonFrames::maxFrameSize);
    assert(apply(valid, renderer, error));
    many += R"(,{"op":"pixel","x":1,"y":1,"color":"#FFFFFF"}]})";
    const int afterValid = renderer.begins;
    assert(!apply(many, renderer, error));
    assert(renderer.begins == afterValid);
    assert(renderer.begins == renderer.ends);

    std::ifstream skill("skills/esp-widget/SKILL.md");
    assert(skill);
    std::string documentation((std::istreambuf_iterator<char>(skill)), std::istreambuf_iterator<char>());
    JsonFrames frames;
    ExampleContext context{&renderer, 0};
    size_t position = 0;
    while ((position = documentation.find("```json\n", position)) != std::string::npos) {
        position += strlen("```json\n");
        size_t end = documentation.find("\n```", position);
        assert(end != std::string::npos);
        std::string example = documentation.substr(position, end - position);
        DynamicJsonDocument wrapper(8192);
        wrapper["from"] = "sender";
        JsonObject outerArg = wrapper.createNestedArray("args").createNestedObject();
        outerArg["type"] = "text/plain";
        outerArg["text"] = example;
        std::string wrapped;
        serializeJson(wrapper, wrapped);
        assert(wrapped.size() <= JsonFrames::maxFrameSize);
        size_t middle = wrapped.size() / 2;
        frames.push(reinterpret_cast<const uint8_t *>(wrapped.data()), middle,
                    onExample, onExampleOverflow, &context);
        frames.push(reinterpret_cast<const uint8_t *>(wrapped.data() + middle), wrapped.size() - middle,
                    onExample, onExampleOverflow, &context);
        position = end;
    }
    assert(context.frames == 2);

    std::string largeScreen = R"({"version":1,"draw":[)";
    for (size_t i = 0; i < 30; ++i) {
        if (i) largeScreen += ',';
        largeScreen += R"({"op":"line","x1":0,"y1":0,"x2":319,"y2":151,"color":"#FFFFFF"})";
    }
    largeScreen += "]}";
    DynamicJsonDocument wrapper(8192);
    wrapper["from"] = "sender";
    JsonObject arg = wrapper.createNestedArray("args").createNestedObject();
    arg["type"] = "text/plain";
    arg["text"] = largeScreen;
    std::string largeFrame;
    serializeJson(wrapper, largeFrame);
    assert(largeFrame.size() > 2047 && largeFrame.size() <= JsonFrames::maxFrameSize);
    frames.push(reinterpret_cast<const uint8_t *>(largeFrame.data()), largeFrame.size(),
                onExample, onExampleOverflow, &context);
    assert(context.frames == 3);
}
