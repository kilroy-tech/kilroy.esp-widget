#include <Arduino.h>
#include <ArduinoJson.h>
#include <KilroyESP.h>
#include <KilroyScreen.h>
#include <KilroySwarm.h>
#include <Preferences.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <XPT2046_Touchscreen.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <atomic>
#include <new>
#include <sodium.h>
#include <time.h>

#include "JsonFrames.h"
#include "ActivityIndicator.h"
#include "AppSettings.h"
#include "ButtonLayout.h"
#include "MessageEncoder.h"
#include "SettingsWeb.h"
#include "TouchPress.h"
#include "WifiSignal.h"
#include "WifiRecovery.h"
#include "WifiStartup.h"
#include "WordWrap.h"

namespace {
constexpr int touchCs = 33;
constexpr time_t earliestValidTime = 1577836800; // 2020-01-01 UTC
constexpr size_t messageQueueLength = 8;
static_assert(buttonCount == KilroyScreen::buttonCount, "screen button count must match settings");
static_assert(sizeof(ButtonSettings::title) == KilroyScreen::maxLabelBytes + 1,
              "screen button label limit must match settings");
static_assert(sizeof(ButtonSettings::text) == KilroyScreen::maxSendBytes + 1,
              "screen button payload limit must match settings");

struct Message {
    enum class Kind { Command, Error, Notice, SendError } kind{};
    char text[JsonFrames::bufferSize]{};
    KilroyESP::Operation operation{};
    size_t argumentOffset{};
    bool local{};
    bool action{};
    uint32_t actionId{};
    const char *error{};
};

struct SendRequest {
    char text[KilroyESP::outputCapacity];
    bool result;
    uint32_t actionId;
};

struct PeerInput {
    bool active;
    uint8_t key[32];
    JsonFrames frames;
};

TFT_eSPI display;
SPIClass touchSpi(HSPI);
XPT2046_Touchscreen touch(touchCs);
TouchPress touchPress;
ActivityIndicator activity;
uint32_t nextActionId = 0;
AppSettings settings = defaultSettings();
ButtonSettings activeButtons[buttonCount]{};
SettingsWeb settingsWeb(settings);
QueueHandle_t messages;
QueueHandle_t peerStates;
QueueHandle_t sendRequests;
PeerInput inputs[KilroySwarm::maxPeers]{};
bool swarmStarted = false;
bool peerConnected = false;
bool hasMessage = false;
bool initialized = false;
bool messageError = false;
bool startupUrlAllowed = true;
wl_status_t previousWifi = WL_IDLE_STATUS;
int wifiRows = 0;
WifiRecovery wifiRecovery;
std::atomic<uint32_t> wifiDisconnects{0};

void drawIndicators() {
    display.fillRect(display.width() - 82, 6, 80, 16, TFT_BLACK);
    if (activity.active()) {
        static constexpr int8_t dx[] = {0, 3, 4, 3, 0, -3, -4, -3};
        static constexpr int8_t dy[] = {-4, -3, 0, 3, 4, 3, 0, -3};
        int x = display.width() - 73;
        display.drawCircle(x, 13, 5, TFT_DARKGREY);
        display.fillCircle(x + dx[activity.frame()], 13 + dy[activity.frame()], 1, TFT_WHITE);
    }
    if (messageError) {
        display.drawLine(display.width() - 60, 9, display.width() - 52, 17, TFT_RED);
        display.drawLine(display.width() - 52, 9, display.width() - 60, 17, TFT_RED);
    }
    int wifiX = display.width() - 33;
    for (int row = 0; row < wifiRows; ++row) {
        int y = 17 - row;
        int halfWidth = (20 - y) * 7 / 14 - 1;
        display.drawFastHLine(wifiX - halfWidth, y, 2 * halfWidth + 1, TFT_GREEN);
    }
    display.drawTriangle(wifiX - 7, 6, wifiX + 7, 6, wifiX, 20, TFT_WHITE);
    display.drawCircle(display.width() - 13, 13, 7, TFT_WHITE);
    display.fillCircle(display.width() - 13, 13, 5,
                       peerConnected && previousWifi == WL_CONNECTED ? TFT_GREEN : TFT_BLACK);
}

void drawControls() {
    drawIndicators();
    ButtonLayout layout(display.width(), display.height());
    for (size_t i = 0; i < buttonCount; ++i) {
        int x = layout.x(i);
        bool enabled = activeButtons[i].title[0] != '\0';
        uint16_t color = enabled ? TFT_BLUE : TFT_DARKGREY;
        display.fillRoundRect(x, layout.y, layout.width, 36, 5, color);
        display.drawRoundRect(x, layout.y, layout.width, 36, 5, TFT_WHITE);
        display.setTextColor(TFT_WHITE, color);
        display.setTextSize(1);
        display.drawCentreString(activeButtons[i].title, x + layout.width / 2, layout.y + 14, 1);
    }
}

class ScreenRenderer : public KilroyScreen::Renderer {
public:
    void begin() override {
        startupUrlAllowed = false;
        display.fillRect(0, 0, display.width() - 26, 26, TFT_BLACK);
        display.setViewport(0, 26, KilroyScreen::canvasWidth, KilroyScreen::canvasHeight);
    }

    void draw(const KilroyScreen::Command &c) override {
        using KilroyScreen::Operation;
        switch (c.op) {
        case Operation::ClearScreen:
            display.fillRect(0, 0, KilroyScreen::canvasWidth, KilroyScreen::canvasHeight, TFT_BLACK);
            break;
        case Operation::Pixel:
            display.drawPixel(c.x1, c.y1, c.color);
            break;
        case Operation::Line:
            display.drawLine(c.x1, c.y1, c.x2, c.y2, c.color);
            break;
        case Operation::FillRect:
            display.fillRect(c.x1, c.y1, c.width, c.height, c.color);
            break;
        case Operation::Rect:
            if (c.hasFill) display.fillRect(c.x1, c.y1, c.width, c.height, c.fill);
            if (c.hasStroke) display.drawRect(c.x1, c.y1, c.width, c.height, c.stroke);
            break;
        case Operation::RoundRect:
            if (c.hasFill) display.fillRoundRect(c.x1, c.y1, c.width, c.height, c.radius, c.fill);
            if (c.hasStroke) display.drawRoundRect(c.x1, c.y1, c.width, c.height, c.radius, c.stroke);
            break;
        case Operation::Circle:
            if (c.hasFill) display.fillCircle(c.x1, c.y1, c.radius, c.fill);
            if (c.hasStroke) display.drawCircle(c.x1, c.y1, c.radius, c.stroke);
            break;
        case Operation::Ellipse:
            if (c.hasFill) display.fillEllipse(c.x1, c.y1, c.rx, c.ry, c.fill);
            if (c.hasStroke) display.drawEllipse(c.x1, c.y1, c.rx, c.ry, c.stroke);
            break;
        case Operation::Triangle:
            if (c.hasFill) display.fillTriangle(c.x1, c.y1, c.x2, c.y2, c.x3, c.y3, c.fill);
            if (c.hasStroke) display.drawTriangle(c.x1, c.y1, c.x2, c.y2, c.x3, c.y3, c.stroke);
            break;
        case Operation::Text:
            display.setTextDatum(c.align == KilroyScreen::Alignment::Center ? TC_DATUM
                                 : c.align == KilroyScreen::Alignment::Right ? TR_DATUM : TL_DATUM);
            display.setTextWrap(false, false);
            display.setTextColor(c.color);
            display.setTextSize(c.size);
            display.drawString(c.text, c.x1, c.y1, 1);
            display.setTextDatum(TL_DATUM);
            display.setTextWrap(true, false);
            break;
        }
    }

    void button(const KilroyScreen::Button &button) override {
        ButtonSettings &target = activeButtons[button.slot - 1];
        if (button.enabled) {
            strlcpy(target.title, button.label, sizeof(target.title));
            strlcpy(target.text, button.send, sizeof(target.text));
        } else {
            target.title[0] = '\0';
            target.text[0] = '\0';
        }
    }

    void end() override {
        display.resetViewport();
        drawControls();
    }
};

bool drawWrappedText(const char *text, int width) {
    display.setCursor(0, 0);
    display.setTextFont(1);
    display.setTextSize(2);
    display.setTextWrap(false, false);
    size_t columns = static_cast<size_t>(width / display.textWidth("M", 1));
    bool ok = wrapWords(text, columns, [](const char *line, size_t length) {
        for (size_t i = 0; i < length; ++i) display.write(static_cast<uint8_t>(line[i]));
        display.write('\n');
    });
    display.setTextWrap(true, false);
    return ok;
}

bool drawCanvasText(const char *message) {
    startupUrlAllowed = false;
    display.fillRect(0, 0, display.width() - 26, 26, TFT_BLACK);
    display.setViewport(0, 26, KilroyScreen::canvasWidth, KilroyScreen::canvasHeight);
    display.fillRect(0, 0, KilroyScreen::canvasWidth, KilroyScreen::canvasHeight, TFT_BLACK);
    display.setTextColor(TFT_WHITE, TFT_BLACK);
    bool ok = drawWrappedText(message, KilroyScreen::canvasWidth);
    display.resetViewport();
    return ok;
}

class DeviceCapabilities : public KilroyESP::Capabilities {
public:
    bool display(JsonObjectConst screen, const char *&error) override {
        ScreenRenderer renderer;
        if (!KilroyScreen::render(screen, renderer, error)) return false;
        hasMessage = true;
        return true;
    }

    bool text(const char *message, const char *&error) override {
        if (!drawCanvasText(message)) {
            error = "Cannot wrap display text";
            return false;
        }
        hasMessage = true;
        return true;
    }

    bool status(JsonDocument &state, const char *&) override {
        state["id"] = settings.node;
        state["display"] = true;
        state["clear_screen"] = true;
        state["text"] = true;
        state["touch"] = true;
        state["canvas_width"] = KilroyScreen::canvasWidth;
        state["canvas_height"] = KilroyScreen::canvasHeight;
        state["max_message_bytes"] = JsonFrames::maxFrameSize;
        state["max_draw_commands"] = KilroyScreen::maxCommands;
        state["max_peers"] = KilroySwarm::maxPeers;
        state["connected"] = peerConnected && previousWifi == WL_CONNECTED;
        if (previousWifi == WL_CONNECTED) {
            String ip = WiFi.localIP().toString();
            state["ip"] = ip;
            state["settings_url"] = "http://" + ip + "/";
        } else {
            state["ip"] = nullptr;
            state["settings_url"] = nullptr;
        }
        state["message_error"] = messageError;
        state.createNestedArray("sensors");
        JsonArray buttons = state.createNestedArray("buttons");
        for (size_t i = 0; i < buttonCount; ++i) {
            JsonObject button = buttons.createNestedObject();
            button["slot"] = i + 1;
            button["label"] = activeButtons[i].title;
            button["enabled"] = activeButtons[i].title[0] != '\0';
        }
        return true;
    }

    bool acknowledge(const char *eventId, const char *&) override {
        Serial.printf("ESP acknowledgement received: %s\n", eventId);
        return true;
    }
};

void show(const char *heading, const char *text) {
    display.fillScreen(TFT_BLACK);
    display.setViewport(8, 8, display.width() - 96, 20);
    display.setCursor(0, 0);
    display.setTextColor(TFT_YELLOW, TFT_BLACK);
    display.setTextFont(1);
    display.setTextSize(2);
    display.println(heading);
    display.resetViewport();
    display.setViewport(8, 36, display.width() - 16, display.height() - 105);
    display.setTextColor(TFT_WHITE, TFT_BLACK);
    if (!drawWrappedText(text, display.width() - 16)) {
        Serial.println("Cannot wrap internal display message");
        messageError = true;
    }
    display.resetViewport();
    if (startupUrlAllowed && previousWifi == WL_CONNECTED) {
        display.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
        display.setTextSize(1);
        display.setCursor(8, display.height() - 62);
        display.printf("Settings: http://%s", WiFi.localIP().toString().c_str());
    }
    drawControls();
}

void showConnectedStatus() {
    char text[sizeof(settings.swarm) + sizeof(settings.node) + sizeof("Connected to  as ")];
    snprintf(text, sizeof(text), "Connected to %s as %s", settings.swarm, settings.node);
    show("esp-widget", text);
}

void report(void *, const char *line) {
    Serial.printf("Swarm: %s\n", line);
}

void queueMessage(const Message &message) {
    if (xQueueSend(messages, &message, portMAX_DELAY) != pdTRUE)
        Serial.println("Swarm: display queue full; message dropped");
}

void queueMessageError() {
    Message message{};
    message.kind = Message::Kind::Error;
    queueMessage(message);
}

PeerInput *findInput(const uint8_t key[32]) {
    for (auto &input : inputs)
        if (input.active && memcmp(input.key, key, sizeof(input.key)) == 0) return &input;
    return nullptr;
}

void onPeer(void *, const uint8_t key[32], bool connected) {
    PeerInput *input = findInput(key);
    if (!connected) {
        if (input) {
            input->active = false;
            input->frames.reset();
        }
    } else if (!input) {
        for (auto &candidate : inputs) {
            if (!candidate.active) {
                input = &candidate;
                break;
            }
        }
    }
    if (connected && !input) {
        Serial.println("Swarm: no input buffer for connected peer");
        return;
    }
    if (connected) {
        memcpy(input->key, key, sizeof(input->key));
        input->frames.reset();
        input->active = true;
    }
    size_t connectedCount = 0;
    for (const auto &candidate : inputs) connectedCount += candidate.active;
    Serial.printf("Swarm: %u open peer(s), %u bytes free heap\n",
                  static_cast<unsigned>(connectedCount), static_cast<unsigned>(ESP.getFreeHeap()));
    bool anyConnected = connectedCount > 0;
    xQueueOverwrite(peerStates, &anyConnected);
}

void onFrame(void *, char *frame) {
    DynamicJsonDocument doc(KilroyScreen::jsonDocumentCapacity);
    DeserializationError error = deserializeJson(doc, static_cast<const char *>(frame));
    if (error) {
        Serial.printf("Swarm: invalid message JSON: %s\n", error.c_str());
        queueMessageError();
        return;
    }
    JsonObject arg = doc["args"][0];
    if (!arg || !arg.containsKey("text")) {
        Serial.println("Swarm: ignoring non-display message without text argument");
        return;
    }
    if (!arg["text"].is<const char *>()) {
        Serial.println("Swarm: message text argument must be a string");
        queueMessageError();
        return;
    }

    const char *text = arg["text"];
    Message message{};
    if (strlen(text) != arg["text"].as<JsonString>().size() ||
        strlcpy(message.text, text, sizeof(message.text)) >= sizeof(message.text)) {
        Serial.println("Swarm: command text contains a NUL or exceeds receive buffer");
        queueMessageError();
        return;
    }
    KilroyESP::Command command;
    if (KilroyESP::parse(message.text, settings.node, command) == KilroyESP::ParseResult::Ignored)
        return;
    message.operation = command.operation;
    message.local = command.local;
    message.error = command.error;
    if (command.argument) message.argumentOffset = command.argument - message.text;
    queueMessage(message);
}

void onOverflow(void *) {
    Serial.printf("Swarm: JSON message exceeds %u bytes\n",
                  static_cast<unsigned>(JsonFrames::maxFrameSize));
    queueMessageError();
}

void onData(void *, const uint8_t key[32], const uint8_t *data, size_t length) {
    PeerInput *input = findInput(key);
    if (!input) {
        Serial.println("Swarm: data received from an untracked peer");
        return;
    }
    input->frames.push(data, length, onFrame, onOverflow, nullptr);
}

bool loadSeed(uint8_t seed[32]) {
    Preferences prefs;
    if (!prefs.begin("kilroy-swarm", false)) {
        Serial.println("Cannot open swarm identity storage");
        return false;
    }
    bool ok = false;
    if (prefs.isKey("seed")) {
        ok = prefs.getBytesLength("seed") == 32 && prefs.getBytes("seed", seed, 32) == 32;
    } else {
        esp_fill_random(seed, 32);
        ok = prefs.putBytes("seed", seed, 32) == 32;
    }
    prefs.end();
    if (!ok) Serial.println("Cannot load or save swarm identity");
    return ok;
}

void showError(const char *text) {
    Message message{};
    message.kind = Message::Kind::Notice;
    strlcpy(message.text, text, sizeof(message.text));
    queueMessage(message);
}

void sendError(const SendRequest &request, const char *text) {
    Message message{};
    message.kind = Message::Kind::SendError;
    message.action = !request.result;
    message.actionId = request.actionId;
    strlcpy(message.text, text, sizeof(message.text));
    queueMessage(message);
}

void sendSwarmMessage(KilroySwarm &swarm, const SendRequest &request) {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("Cannot send: Wi-Fi disconnected");
        sendError(request, "Cannot send: Wi-Fi disconnected");
        return;
    }
    if (!request.text[0]) {
        Serial.println("Cannot send: empty slash command");
        sendError(request, "Cannot send: empty slash command");
        return;
    }
    time_t now = time(nullptr);
    if (now < earliestValidTime) {
        Serial.println("Cannot send: waiting for time synchronization");
        sendError(request, "Cannot send: waiting for time sync");
        return;
    }
    char payload[JsonFrames::bufferSize];
    if (!buildMessage(payload, sizeof(payload), settings.node, request.text,
                      static_cast<int64_t>(now))) {
        Serial.println("Cannot build swarm message");
        sendError(request, "Cannot build swarm message");
        return;
    }
    auto result = swarm.broadcast(reinterpret_cast<const uint8_t *>(payload), strlen(payload));
    if (!result.valid || result.peers == 0) {
        Serial.println("Cannot send: no connected swarm peers");
        sendError(request, "Cannot send: no connected peers");
    } else if (result.queued != result.peers) {
        Serial.printf("Swarm message queued for %u of %u peers\n",
                      static_cast<unsigned>(result.queued), static_cast<unsigned>(result.peers));
        sendError(request, "Message could not reach all peers");
    } else {
        Serial.printf("%s queued for %u peer(s): %s\n", request.result ? "ESP result" : "ESP action",
                      static_cast<unsigned>(result.queued), request.text);
    }
}

void swarmTask(void *) {
    uint8_t seed[32];
    if (!loadSeed(seed)) {
        showError("Cannot load swarm identity");
        vTaskDelete(nullptr);
        return;
    }
    IPAddress ip = WiFi.localIP();
    uint8_t localIp[4] = {ip[0], ip[1], ip[2], ip[3]};
    KilroySwarm *swarm = new (std::nothrow) KilroySwarm;
    if (!swarm || !swarm->begin(settings.swarm, seed, localIp, onData, onPeer, report, nullptr)) {
        Serial.println("Cannot initialize swarm");
        showError("Cannot initialize swarm");
        sodium_memzero(seed, sizeof(seed));
        vTaskDelete(nullptr);
        return;
    }
    sodium_memzero(seed, sizeof(seed));
    Serial.printf("Swarm: %u bytes free heap after initialization\n",
                  static_cast<unsigned>(ESP.getFreeHeap()));
    bool wifiConnected = WiFi.status() == WL_CONNECTED && ip != IPAddress(0, 0, 0, 0);
    uint32_t seenDisconnects = wifiDisconnects.load();
    IPAddress swarmIp = ip;
    for (;;) {
        bool connected = WiFi.status() == WL_CONNECTED;
        if (connected) {
            IPAddress currentIp = WiFi.localIP();
            uint32_t disconnects = wifiDisconnects.load();
            if (!wifiConnected || currentIp != swarmIp || disconnects != seenDisconnects) {
                uint8_t address[4] = {currentIp[0], currentIp[1], currentIp[2], currentIp[3]};
                swarm->networkRestored(address);
                swarmIp = currentIp;
                seenDisconnects = disconnects;
            }
        }
        wifiConnected = connected;
        swarm->poll();
        SendRequest request{};
        if (xQueueReceive(sendRequests, &request, 0) == pdTRUE) sendSwarmMessage(*swarm, request);
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void handleTouch() {
    const bool pressed = touch.touched();
    if (!touchPress.update(pressed, millis())) return;
    TS_Point point = touch.getPoint();
    int x = constrain(map(point.x, 200, 3900, 0, display.width() - 1), 0, display.width() - 1);
    int y = constrain(map(point.y, 200, 3900, 0, display.height() - 1), 0, display.height() - 1);
    Serial.printf("Touch: raw %d,%d mapped %d,%d\n", point.x, point.y, x, y);
    ButtonLayout layout(display.width(), display.height());
    int button = layout.hit(x, y);
    if (button < 0 || !activeButtons[button].title[0]) return;
    if (!peerConnected || previousWifi != WL_CONNECTED || !swarmStarted) {
        Serial.println("Cannot send: no connected swarm peers");
        messageError = true;
        hasMessage = true;
        drawIndicators();
        return;
    }
    SendRequest request{};
    String ip = WiFi.localIP().toString();
    String settingsUrl = "http://" + ip + "/";
    const char *templateError = nullptr;
    if (!KilroyESP::expandTask(request.text, sizeof(request.text), activeButtons[button].text, settings.node,
                              ip.c_str(), settingsUrl.c_str(), templateError)) {
        Serial.printf("Cannot expand button task: %s\n", templateError);
        messageError = true;
        hasMessage = true;
        drawIndicators();
        return;
    }
    request.actionId = ++nextActionId;
    if (xQueueSend(sendRequests, &request, 0) != pdTRUE) {
        Serial.println("Cannot send: request queue is full");
        messageError = true;
        hasMessage = true;
        drawIndicators();
    } else {
        activity.start(millis(), request.actionId);
        hasMessage = true;
        drawIndicators();
    }
}

bool connectSavedWifi() {
    if (WiFi.status() == WL_CONNECTED) return true;
    Serial.println("Trying saved Wi-Fi for up to 30 seconds");
    WifiStartup attempt(millis());
    wl_status_t initial = WiFi.begin();
    if (initial == WL_CONNECT_FAILED)
        Serial.println("Saved Wi-Fi connection could not start; will retry");
    wl_status_t previous = WL_IDLE_STATUS;
    for (;;) {
        wl_status_t status = WiFi.status();
        if (status != previous) {
            Serial.printf("Saved Wi-Fi status: %d\n", static_cast<int>(status));
            previous = status;
        }
        bool disconnected = status == WL_DISCONNECTED || status == WL_CONNECT_FAILED ||
                            status == WL_NO_SSID_AVAIL || status == WL_CONNECTION_LOST;
        switch (attempt.update(millis(), status == WL_CONNECTED, disconnected)) {
        case WifiStartup::Action::Connected:
            Serial.println("Connected to saved Wi-Fi");
            return true;
        case WifiStartup::Action::TimedOut:
            Serial.println("Saved Wi-Fi timed out; opening setup portal");
            return WiFi.status() == WL_CONNECTED;
        case WifiStartup::Action::Retry:
            Serial.println("Retrying saved Wi-Fi");
            if (WiFi.begin() == WL_CONNECT_FAILED)
                Serial.println("Saved Wi-Fi retry could not start");
            break;
        case WifiStartup::Action::Wait:
            break;
        }
        delay(100);
    }
}
}

void setup() {
    Serial.begin(115200);
    memcpy(activeButtons, settings.buttons, sizeof(activeButtons));
    display.init();
    display.setRotation(1);
    display.setTextWrap(true, false);
    show("esp-widget", "Connecting to Wi-Fi...");

    messages = xQueueCreate(messageQueueLength, sizeof(Message));
    peerStates = xQueueCreate(1, sizeof(bool));
    sendRequests = xQueueCreate(messageQueueLength, sizeof(SendRequest));
    if (!messages || !peerStates || !sendRequests) {
        Serial.println("Cannot create application queues");
        show("Error", "Cannot create application queues");
        return;
    }
    touchSpi.begin(25, 39, 32, touchCs);
    if (!touch.begin(touchSpi)) {
        Serial.println("Cannot initialize touchscreen");
        show("Error", "Cannot initialize touchscreen");
        return;
    }
    touch.setRotation(1);
    bool forceWifiPortal = false;
    if (!loadSettings(settings, forceWifiPortal)) {
        Serial.println("Cannot load settings");
        show("Error", "Cannot load settings from storage");
        return;
    }
    memcpy(activeButtons, settings.buttons, sizeof(activeButtons));
    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
        if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            ++wifiDisconnects;
            Serial.printf("Wi-Fi disconnected: reason %u\n", info.wifi_sta_disconnected.reason);
        }
    });
    if (!WiFi.mode(WIFI_STA)) {
        Serial.println("Cannot initialize Wi-Fi");
        show("Error", "Cannot initialize Wi-Fi");
        return;
    }
    WiFi.setAutoReconnect(true);
    wifi_config_t wifiConfig{};
    esp_err_t wifiConfigResult = esp_wifi_get_config(WIFI_IF_STA, &wifiConfig);
    bool hasSavedWifi = wifiConfig.sta.ssid[0] != '\0';
    sodium_memzero(&wifiConfig, sizeof(wifiConfig));
    if (wifiConfigResult != ESP_OK) {
        Serial.printf("Cannot read saved Wi-Fi configuration: %d\n", wifiConfigResult);
        show("Error", "Cannot read Wi-Fi configuration");
        return;
    }
    if (!forceWifiPortal) WiFi.persistent(false);
    uint8_t randomBytes[6];
    esp_fill_random(randomBytes, sizeof(randomBytes));
    char portalPassword[13];
    snprintf(portalPassword, sizeof(portalPassword), "%02X%02X%02X%02X%02X%02X",
             randomBytes[0], randomBytes[1], randomBytes[2],
             randomBytes[3], randomBytes[4], randomBytes[5]);
    char portalName[20];
    snprintf(portalName, sizeof(portalName), "Kilroy-%04X",
             static_cast<unsigned>(ESP.getEfuseMac() & 0xffff));
    WiFiManager wifiManager;
    wifiManager.setDebugOutput(false);
    wifiManager.setConnectTimeout(20);
    wifiManager.setConnectRetries(2);
    if (hasSavedWifi && !forceWifiPortal) {
        wifiManager.setConfigPortalTimeout(120);
        wifiManager.setAPClientCheck(true);
    }
    wifiManager.setAPCallback([&](WiFiManager *manager) {
        if (!(WiFi.getMode() & WIFI_AP) || WiFi.softAPIP() == IPAddress(0, 0, 0, 0)) {
            Serial.println("Cannot start Wi-Fi setup hotspot; retrying");
            show("Wi-Fi setup", "Cannot start hotspot. Retrying...");
            manager->stopConfigPortal();
            return;
        }
        char instructions[128];
        snprintf(instructions, sizeof(instructions), "Join Wi-Fi: %s\nPassword: %s\nOpen: http://192.168.4.1",
                 portalName, portalPassword);
        Serial.printf("Wi-Fi setup portal: %s at 192.168.4.1\n", portalName);
        show("Wi-Fi setup", instructions);
    });
    while (true) {
        if (!forceWifiPortal && hasSavedWifi && connectSavedWifi()) break;
        if (wifiManager.startConfigPortal(portalName, portalPassword)) break;
        if (!forceWifiPortal && hasSavedWifi && WiFi.status() == WL_CONNECTED) break;
        Serial.println("Wi-Fi setup stopped or timed out; retrying");
        show("esp-widget", "Retrying Wi-Fi...");
        delay(5000);
    }
    if (forceWifiPortal && !clearWifiPortalRequest()) {
        Serial.println("Cannot clear Wi-Fi setup request");
        show("Error", "Cannot save Wi-Fi setup state");
        return;
    }
    settingsWeb.begin();
    if (!KilroyESP::validId(settings.node)) {
        Serial.println("Invalid ESP ID: set node name to 1-31 letters, digits, underscores or hyphens");
        show("Error", "Set a valid ESP ID in settings");
    } else {
        Serial.printf("ESP command ID: %s\n", settings.node);
    }
    initialized = true;
}

void loop() {
    if (!initialized) {
        delay(1000);
        return;
    }
    settingsWeb.process();
    wl_status_t status = WiFi.status();
    switch (wifiRecovery.update(millis(), status == WL_CONNECTED)) {
    case WifiRecovery::Action::Reconnect:
        Serial.println("Wi-Fi recovery: retrying saved network");
        if (!WiFi.reconnect())
            Serial.println("Wi-Fi recovery: reconnect could not start; will retry");
        break;
    case WifiRecovery::Action::Restart: {
        Serial.println("Wi-Fi recovery: restarting driver after 60 seconds offline");
        esp_err_t error = esp_wifi_stop();
        if (error != ESP_OK) Serial.printf("Wi-Fi recovery: stop failed (%d)\n", error);
        error = esp_wifi_start();
        if (error != ESP_OK) Serial.printf("Wi-Fi recovery: start failed (%d)\n", error);
        if (WiFi.begin() == WL_CONNECT_FAILED)
            Serial.println("Wi-Fi recovery: connection could not start; will retry");
        break;
    }
    case WifiRecovery::Action::Wait:
        break;
    }
    static uint32_t lastSignalCheck = 0;
    if (status != previousWifi) {
        previousWifi = status;
        wifiRows = wifiSignalRows(status == WL_CONNECTED,
                                  status == WL_CONNECTED ? WiFi.RSSI() : 0);
        lastSignalCheck = millis();
        Serial.printf("Wi-Fi status: %d\n", static_cast<int>(status));
        if (status == WL_CONNECTED) {
            Serial.printf("Wi-Fi connected: %s\n", WiFi.localIP().toString().c_str());
            esp_err_t error = esp_wifi_set_ps(WIFI_PS_NONE);
            if (error != ESP_OK) Serial.printf("Could not disable Wi-Fi sleep: %d\n", error);
            configTime(0, 0, "pool.ntp.org", "time.nist.gov");
            if (!hasMessage) {
                if (peerConnected) showConnectedStatus();
                else show("esp-widget", "Joining swarm...");
            }
        } else {
            if (!hasMessage) show("esp-widget", "Waiting for Wi-Fi...");
        }
        drawControls();
    }
    if (status == WL_CONNECTED && millis() - lastSignalCheck >= 3000) {
        lastSignalCheck = millis();
        int rows = wifiSignalRows(true, WiFi.RSSI());
        if (rows != wifiRows) {
            wifiRows = rows;
            drawIndicators();
        }
    }
    if (status == WL_CONNECTED && !swarmStarted && KilroyESP::validId(settings.node)) {
        if (xTaskCreate(swarmTask, "swarm", 32768, nullptr, 1, nullptr) != pdPASS) {
            Serial.println("Cannot create swarm task");
            show("Error", "Cannot create swarm task");
        } else {
            swarmStarted = true;
        }
    }
    bool connected;
    if (xQueueReceive(peerStates, &connected, 0) == pdTRUE) {
        peerConnected = connected;
        if (!hasMessage) {
            if (previousWifi != WL_CONNECTED) show("esp-widget", "Waiting for Wi-Fi...");
            else if (connected) showConnectedStatus();
            else show("esp-widget", "Waiting for swarm peers...");
        }
        else
            drawControls();
    }
    static Message message;
    for (size_t processed = 0; processed < messageQueueLength &&
                               xQueueReceive(messages, &message, 0) == pdTRUE; ++processed) {
        if (message.kind == Message::Kind::Error) {
            messageError = true;
            drawControls();
        } else if (message.kind == Message::Kind::Notice) {
            hasMessage = true;
            messageError = true;
            show("Error", message.text);
        } else if (message.kind == Message::Kind::SendError) {
            Serial.printf("Swarm send error: %s\n", message.text);
            if (message.action) activity.stopFor(message.actionId);
            messageError = true;
            drawIndicators();
        } else {
            activity.stop();
            KilroyESP::Command command;
            command.operation = message.operation;
            command.argument = message.text + message.argumentOffset;
            command.local = message.local;
            command.error = message.error;
            DeviceCapabilities capabilities;
            SendRequest response{};
            response.result = true;
            const char *error = nullptr;
            KilroyESP::Outcome outcome = KilroyESP::execute(command, settings.node, capabilities,
                                                           response.text, sizeof(response.text), error);
            messageError = outcome != KilroyESP::Outcome::Success &&
                           outcome != KilroyESP::Outcome::Acknowledged;
            if (error) Serial.printf("ESP command failed: %s\n", error);
            if (response.text[0] && xQueueSend(sendRequests, &response, 0) != pdTRUE) {
                Serial.println("Cannot queue ESP result: outbound queue full");
                messageError = true;
            }
            drawControls();
        }
    }
    handleTouch();
    bool wasActive = activity.active();
    if (activity.update(millis())) {
        if (wasActive && !activity.active()) Serial.println("Button activity indicator timed out");
        drawIndicators();
    }
    delay(50);
}
