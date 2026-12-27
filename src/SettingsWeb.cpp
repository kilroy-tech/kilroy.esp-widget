#include "SettingsWeb.h"

#include <KilroyESP.h>
#include <Preferences.h>
#include <string.h>

namespace {
constexpr char settingsNamespace[] = "esp-shell";

bool setWifiPortalRequest(bool requested) {
    Preferences prefs;
    if (!prefs.begin(settingsNamespace, false)) return false;
    bool ok = prefs.putBool("wifi-portal", requested) == 1;
    prefs.end();
    return ok;
}

bool copyField(char *dest, size_t capacity, const String &value) {
    if (value.length() >= capacity || strlen(value.c_str()) != value.length()) return false;
    memcpy(dest, value.c_str(), value.length() + 1);
    return true;
}

void appendEscaped(String &page, const char *value) {
    while (*value) {
        switch (*value) {
        case '&': page += F("&amp;"); break;
        case '<': page += F("&lt;"); break;
        case '>': page += F("&gt;"); break;
        case '"': page += F("&quot;"); break;
        case '\'': page += F("&#39;"); break;
        default: page += *value; break;
        }
        ++value;
    }
}
}

bool loadSettings(AppSettings &settings, bool &forceWifiPortal) {
    Preferences prefs;
    if (!prefs.begin(settingsNamespace, false)) return false;
    forceWifiPortal = prefs.getBool("wifi-portal", false);
    bool ok = true;
    if (prefs.isKey("settings")) {
        ok = prefs.getBytesLength("settings") == sizeof(settings) &&
             prefs.getBytes("settings", &settings, sizeof(settings)) == sizeof(settings) &&
             validateSettings(settings);
    } else {
        settings = defaultSettings();
    }
    prefs.end();
    return ok;
}

bool clearWifiPortalRequest() {
    return setWifiPortalRequest(false);
}

SettingsWeb::SettingsWeb(const AppSettings &settings) : settings_(settings) {}

void SettingsWeb::begin() {
    server_.on("/", HTTP_GET, [this]() { showForm(); });
    server_.on("/cancel", HTTP_GET, [this]() {
        server_.sendHeader("Cache-Control", "no-store");
        server_.send(200, "text/html; charset=utf-8",
                     "<!doctype html><html><head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
                     "<title>Settings cancelled</title></head><body>"
                     "<p>Cancelled. No changes were saved and no restart was requested.</p>"
                     "<p><a href=\"/\">Edit settings again</a></p></body></html>");
    });
    server_.on("/settings", HTTP_POST, [this]() { saveForm(); });
    server_.on("/wifi", HTTP_POST, [this]() { requestWifiPortal(); });
    server_.onNotFound([this]() { server_.send(404, "text/plain", "Not found"); });
    server_.begin();
}

void SettingsWeb::showForm() {
    String page;
    if (!page.reserve(12000)) {
        server_.send(503, "text/plain", "Not enough memory to display settings");
        return;
    }
    page += F("<!doctype html><html><head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
              "<title>esp-widget display settings</title><style>"
              "body{font:16px sans-serif;max-width:42rem;margin:2rem auto;padding:0 1rem}"
              "label{display:block;margin:.8rem 0}input,textarea{box-sizing:border-box;width:100%;padding:.5rem}"
              "button,.button{padding:.6rem 1rem;margin:1rem 0}"
              ".button{display:inline-block;border:1px solid #767676;border-radius:2px;"
              "background:#efefef;color:#000;text-decoration:none}fieldset{margin:1rem 0}"
              "</style></head><body><h1>esp-widget display settings</h1>"
              "<p>Anyone on this network can change these settings. Saving restarts the display.</p>"
              "<form method=\"post\" action=\"/settings\">"
              "<label>ESP ID / node name<input name=\"node\" maxlength=\"31\" pattern=\"[A-Za-z0-9_-]+\" required value=\"");
    appendEscaped(page, settings_.node);
    page += F("\"></label><p>Use a unique ID in this swarm: letters, digits, underscores and hyphens only. Commands address this ID.</p>"
              "<label>Swarm name<input name=\"swarm\" maxlength=\"63\" required value=\"");
    appendEscaped(page, settings_.swarm);
    page += F("\"></label><p>To disable a button, clear both its Title and Message, then save. "
              "Its slot remains visible but blank and inactive; there is no separate enabled checkbox. "
              "Titles are limited to 10 ASCII characters; messages to 255 UTF-8 bytes.</p>"
              "<p>Button messages support {{id}}, {{ip}}, and {{settings_url}}. "
              "These are replaced with this device's values when pressed.</p>");
    for (size_t i = 0; i < buttonCount; ++i) {
        page += F("<fieldset><legend>Button ");
        page += String(i + 1);
        page += F("</legend><label>Title<input name=\"title");
        page += String(i);
        page += F("\" maxlength=\"10\" value=\"");
        appendEscaped(page, settings_.buttons[i].title);
        page += F("\"></label><label>Message<textarea name=\"text");
        page += String(i);
        page += F("\" rows=\"2\" maxlength=\"255\">");
        appendEscaped(page, settings_.buttons[i].text);
        page += F("</textarea></label></fieldset>");
    }
    page += F("<button type=\"submit\">Save and restart</button> <a class=\"button\" href=\"/cancel\">Cancel</a></form>"
              "<form method=\"post\" action=\"/wifi\" onsubmit=\"return confirm('Restart into Wi-Fi setup?')\">"
              "<button type=\"submit\">Change Wi-Fi</button></form></body></html>");
    server_.sendHeader("Cache-Control", "no-store");
    server_.send(200, "text/html; charset=utf-8", page);
}

void SettingsWeb::saveForm() {
    AppSettings candidate = settings_;
    if (!server_.hasArg("node") || !server_.hasArg("swarm") ||
        !copyField(candidate.node, sizeof(candidate.node), server_.arg("node")) ||
        !copyField(candidate.swarm, sizeof(candidate.swarm), server_.arg("swarm"))) {
        server_.send(400, "text/plain", "Invalid node or swarm name");
        return;
    }
    for (size_t i = 0; i < buttonCount; ++i) {
        String title = "title" + String(i);
        String text = "text" + String(i);
        if (!server_.hasArg(title) || !server_.hasArg(text) ||
            !copyField(candidate.buttons[i].title, sizeof(candidate.buttons[i].title), server_.arg(title)) ||
            !copyField(candidate.buttons[i].text, sizeof(candidate.buttons[i].text), server_.arg(text))) {
            server_.send(400, "text/plain", "Missing or oversized button field");
            return;
        }
    }
    if (!validateSettings(candidate) || !KilroyESP::validId(candidate.node)) {
        server_.send(400, "text/plain", "Invalid settings; check names, control characters, and button title/message pairs");
        return;
    }
    Preferences prefs;
    if (!prefs.begin(settingsNamespace, false)) {
        server_.send(500, "text/plain", "Cannot open settings storage");
        return;
    }
    bool ok = prefs.putBytes("settings", &candidate, sizeof(candidate)) == sizeof(candidate);
    prefs.end();
    if (!ok) {
        server_.send(500, "text/plain", "Cannot save settings");
        return;
    }
    server_.sendHeader("Cache-Control", "no-store");
    server_.send(200, "text/html; charset=utf-8",
                 "<!doctype html><html><head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
                 "<title>Settings saved</title></head><body>"
                 "<p>Settings saved. The display is restarting; wait a few seconds before editing again.</p>"
                 "<p><a href=\"/\">Edit settings again</a></p></body></html>");
    scheduleRestart();
}

void SettingsWeb::requestWifiPortal() {
    if (!setWifiPortalRequest(true)) {
        server_.send(500, "text/plain", "Cannot request Wi-Fi setup");
        return;
    }
    server_.send(200, "text/plain", "Restarting into Wi-Fi setup. Follow the instructions on the display.");
    scheduleRestart();
}

void SettingsWeb::scheduleRestart() {
    restartAt_ = millis() + 1000;
    restartPending_ = true;
}

void SettingsWeb::process() {
    server_.handleClient();
    if (restartPending_ && static_cast<int32_t>(millis() - restartAt_) >= 0)
        ESP.restart();
}
