#pragma once

inline int wifiSignalRows(bool connected, int rssi) {
    if (!connected) return 0;
    if (rssi <= -90) return 1;
    if (rssi >= -50) return 10;
    return 1 + (rssi + 90) * 9 / 40;
}
