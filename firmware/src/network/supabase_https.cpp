#include "supabase_https.h"
#include "online_identifiers.h"

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

namespace {
constexpr size_t MAX_RESPONSE_BYTES = 8192;
constexpr uint16_t TIMEOUT_MS = 8000;

bool isHttpsOrigin(const char* origin) {
    constexpr char prefix[] = "https://";
    if (!origin || strncmp(origin, prefix, sizeof(prefix) - 1) != 0) return false;
    const char* host = origin + sizeof(prefix) - 1;
    if (!*host) return false;
    for (const char* p = host; *p; ++p) {
        const char c = *p;
        if (c == '/' && p > host && !p[1]) return true;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '-' || c == ':')) return false;
    }
    return true;
}

class ResponseBuffer final : public Stream {
public:
    String body;

    size_t write(uint8_t value) override { return write(&value, 1); }
    size_t write(const uint8_t* data, size_t length) override {
        if (length > MAX_RESPONSE_BYTES - size_t(body.length())) return 0;
        return body.concat(reinterpret_cast<const char*>(data), static_cast<unsigned int>(length))
            ? length : 0;
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    void flush() override {}
};
} // namespace

namespace AmuslateHttps {

Outcome postJson(const char* origin, const char* path, const char* publicApiKey,
                 const char* rootCaPem, const char* humanBearer,
                 const JsonDocument& request, int& httpStatus, JsonDocument& payload, const char* checkinToken) {
    httpStatus = 0;
    payload.clear();
    if (!path || *path != '/' || !publicApiKey || !*publicApiKey || !rootCaPem || !*rootCaPem ||
        !isHttpsOrigin(origin) || request.overflowed()) return Outcome::InvalidRequest;
    if (checkinToken && (humanBearer || strcmp(path, "/functions/v1/device-check-in") != 0 ||
        !AmuslateIdentifiers::isLowerHex(checkinToken, 64))) return Outcome::InvalidRequest;
    if (WiFi.status() != WL_CONNECTED) return Outcome::Unavailable;

    String body;
    if (serializeJson(request, body) != measureJson(request)) return Outcome::InvalidRequest;
    WiFiClientSecure tls;
    tls.setCACert(rootCaPem);
    HTTPClient http;
    String url(origin);
    if (url.endsWith("/")) url.remove(url.length() - 1);
    if (!url.concat(path)) return Outcome::InvalidRequest;
    if (!http.begin(tls, url)) return Outcome::Unavailable;

    http.setConnectTimeout(TIMEOUT_MS);
    http.setTimeout(TIMEOUT_MS);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.addHeader("apikey", publicApiKey);
    if (humanBearer) http.addHeader("Authorization", String("Bearer ") + humanBearer);
    if (checkinToken) http.addHeader("x-device-token", checkinToken);
    http.addHeader("Content-Type", "application/json");

    httpStatus = http.POST(body);
    ResponseBuffer response;
    const int size = http.getSize();
    const bool received = httpStatus > 0 && (size < 0 || size_t(size) <= MAX_RESPONSE_BYTES) &&
                          http.writeToStream(&response) >= 0;
    http.end();
    if (!received || deserializeJson(payload, response.body, DeserializationOption::NestingLimit(12))) {
        payload.clear();
        return Outcome::Unavailable;
    }
    return Outcome::Response;
}

} // namespace AmuslateHttps
