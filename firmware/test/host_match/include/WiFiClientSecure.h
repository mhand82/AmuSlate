#pragma once

class WiFiClientSecure {
public:
    void setCACert(const char* pem) { ca = pem; }
    const char* ca = nullptr;
};
