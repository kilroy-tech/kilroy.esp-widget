#pragma once

#include <WebServer.h>

#include "AppSettings.h"

bool loadSettings(AppSettings &settings, bool &forceWifiPortal);
bool clearWifiPortalRequest();

class SettingsWeb {
public:
    explicit SettingsWeb(const AppSettings &settings);
    void begin();
    void process();

private:
    void showForm();
    void saveForm();
    void requestWifiPortal();
    void scheduleRestart();

    WebServer server_{80};
    const AppSettings &settings_;
    bool restartPending_ = false;
    uint32_t restartAt_ = 0;
};
