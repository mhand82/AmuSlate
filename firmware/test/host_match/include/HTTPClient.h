#pragma once

#include "Arduino.h"
#include "WiFiClientSecure.h"
#include <curl/curl.h>

inline constexpr char testOrigin[] = "https://127.0.0.1:3108";
inline constexpr int HTTPC_DISABLE_FOLLOW_REDIRECTS = 0;
extern bool loseResponse;

// Only the hardware-facing HTTP stack is substituted. The firmware configures
// trust, headers, timeouts, response bounds and JSON parsing itself.
class HTTPClient {
public:
    bool begin(const WiFiClientSecure& tls, const String& target);
    void setConnectTimeout(int ms) { connectMs = ms; }
    void setTimeout(int ms) { timeoutMs = ms; }
    void setFollowRedirects(int policy) { redirects = policy; }
    void addHeader(const char* name, const std::string& value);
    int POST(const String& body);
    int getSize() const { return contentLength; }
    int writeToStream(Stream* stream) const;
    void end() { curl_slist_free_all(headers); headers = nullptr; }

private:
    std::string url, ca, response;
    int connectMs = 0, timeoutMs = 0, redirects = -1, contentLength = -1;
    curl_slist* headers = nullptr;
};
