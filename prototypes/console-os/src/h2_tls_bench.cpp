#if defined(ARDUINO_ARCH_ESP32) && defined(AMUSLATE_H2_TLS_BENCH)
#include <Arduino.h>
#include <WiFi.h>
#include <algorithm>

#include "amuslate/h2_esp32_auth_transport.h"

namespace {
#if __has_include("h2_tls_bench.local.h")
#include "h2_tls_bench.local.h"
#else
constexpr char kBenchSsid[] = "";
constexpr char kBenchPassword[] = "";
constexpr char kBenchBaseUrl[] = "";
constexpr char kBenchWrongHostUrl[] = "";
constexpr char kBenchCaPem[] = "";
constexpr uint64_t kBenchUtc = 0;
#endif

bool configured() {
    return *kBenchSsid && *kBenchBaseUrl && *kBenchWrongHostUrl && *kBenchCaPem && kBenchUtc;
}

bool connectWifi() {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.begin(kBenchSsid, kBenchPassword);
    const uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) delay(100);
    return WiFi.status() == WL_CONNECTED;
}

void runBench() {
    using namespace amuslate;
    if (!configured() || !connectWifi()) {
        Serial.println("H2TLS local fixture configuration or Wi-Fi unavailable");
        return;
    }
    H2Esp32AuthTransport transport(kBenchCaPem);
    if (!transport.installTrustedTime(kBenchUtc)) {
        Serial.println("H2TLS fixture clock rejected");
        return;
    }
    std::string response;
    const auto get = [&](const std::string& url) {
        return transport.request(H2AuthRequest::GetUser, url, "sb_publishable_fixture",
                                 "synthetic-fixture-token", 4096, response);
    };
    if (get(std::string(kBenchBaseUrl) + "/bounded") != 200 ||
        response.size() != 4096 ||
        !std::all_of(response.begin(), response.end(), [](char byte) { return byte == 'x'; })) {
        Serial.println("H2TLS bounded response mismatch");
        return;
    }
    if (get(std::string(kBenchBaseUrl) + "/overflow") >= 0 || !response.empty()) {
        Serial.println("H2TLS oversized response accepted");
        return;
    }
    if (get(std::string(kBenchWrongHostUrl) + "/bounded") >= 0 || !response.empty()) {
        Serial.println("H2TLS mismatched host accepted");
        return;
    }
    Serial.println("H2TLS_BENCH_PASS");
}
}

void setup() {
    Serial.begin(115200);
    Serial.println("H2TLS send T to run the disposable TLS fixture");
}

void loop() {
    static bool attempted = false;
    if (!attempted && Serial.available() && Serial.read() == 'T') {
        attempted = true;
        runBench();
        WiFi.disconnect(false, false);
    }
    delay(50);
}
#endif
