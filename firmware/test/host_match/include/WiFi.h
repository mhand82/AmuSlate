#pragma once

constexpr int WL_CONNECTED = 3;
struct HostWiFi {
    int status() const { return WL_CONNECTED; }
};
inline HostWiFi WiFi;
