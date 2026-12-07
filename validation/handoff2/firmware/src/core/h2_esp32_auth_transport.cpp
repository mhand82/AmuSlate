#include "amuslate/h2_esp32_auth_transport.h"
#include "amuslate/h2_memory_diagnostics.h"

#ifdef ARDUINO_ARCH_ESP32
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_timer.h>
#include <sys/time.h>

#include <limits>

namespace amuslate {
namespace {

class BoundedResponse final : public Stream {
public:
    BoundedResponse(std::string& output, size_t limit) : output_(output), limit_(limit) {}
    size_t write(uint8_t value) override { return write(&value, 1); }
    size_t write(const uint8_t* data, size_t size) override {
        if (size > limit_ - output_.size()) return 0;
        output_.append(reinterpret_cast<const char*>(data), size);
        return size;
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    void flush() override {}

private:
    std::string& output_;
    size_t limit_;
};

}  // namespace

H2Esp32AuthTransport::H2Esp32AuthTransport(const char* trustedCaPem) : caPem_(trustedCaPem) {}

bool H2Esp32AuthTransport::installTrustedTime(uint64_t epochSec) {
    if (epochSec == 0 || epochSec < trustedEpochSec() ||
        epochSec > static_cast<uint64_t>(std::numeric_limits<time_t>::max())) return false;
    const timeval wall{static_cast<time_t>(epochSec), 0};
    if (settimeofday(&wall, nullptr) != 0) return false;
    epochAnchor_ = epochSec;
    monotonicAnchor_ = esp_timer_get_time();
    return true;
}

uint64_t H2Esp32AuthTransport::trustedEpochSec() const {
    const auto monotonic = esp_timer_get_time();
    if (epochAnchor_ == 0 || monotonic < monotonicAnchor_) return 0;
    return epochAnchor_ + static_cast<uint64_t>((monotonic - monotonicAnchor_) / 1000000);
}

int H2Esp32AuthTransport::request(H2AuthRequest method, const std::string& url,
                                const std::string& publishableKey, std::string_view bearer,
                                size_t responseLimit, std::string& response) {
    return perform(url, publishableKey, bearer, method == H2AuthRequest::GetUser,
                   nullptr, responseLimit, response);
}

int H2Esp32AuthTransport::postJson(const std::string& url, const std::string& publishableKey,
                                 std::string_view bearer, const std::string& body,
                                 size_t responseLimit, std::string& response) {
    return perform(url, publishableKey, bearer, false, &body, responseLimit, response);
}

int H2Esp32AuthTransport::perform(const std::string& url, const std::string& publishableKey,
                                std::string_view bearer, bool get, const std::string* body,
                                size_t responseLimit, std::string& response) {
    [[maybe_unused]] const H2MemoryDiagnostics memory("auth_http");
    response.clear();
    const uint64_t trusted = trustedEpochSec();
    const auto wall = time(nullptr);
    if (!caPem_ || !*caPem_ || !trusted || wall <= 0 || bearer.size() > kMaxJwtLen ||
        url.compare(0, 8, "https://") != 0) return -1;
    const auto wallEpoch = static_cast<uint64_t>(wall);
    if (wallEpoch > trusted + 2 || trusted > wallEpoch + 2) return -1;

    WiFiClientSecure tls;
    tls.setCACert(caPem_);
    tls.setHandshakeTimeout(8);
    HTTPClient http;
    if (!http.begin(tls, url.c_str())) return -1;
    http.setConnectTimeout(5000);
    http.setTimeout(5000);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.setReuse(false);
    http.addHeader("apikey", publishableKey.c_str());
    if (!bearer.empty()) {
        String authorization("Bearer ");
        if (!authorization.concat(bearer.data(), bearer.size())) return -1;
        http.addHeader("Authorization", authorization);
        volatile char* header = authorization.begin();
        for (size_t i = 0; i < authorization.length(); ++i) header[i] = 0;
    }

    int status;
    if (body) {
        http.addHeader("Content-Type", "application/json");
        http.addHeader("Accept", "application/json");
        // Arduino HTTPClient uses a mutable pointer for its read-only send buffer.
        auto* data = reinterpret_cast<uint8_t*>(const_cast<char*>(body->data()));
        status = http.sendRequest("POST", data, body->size());
    } else {
        status = get ? http.GET() : http.sendRequest("POST");
    }
    const bool readMoveError = body && status >= 400 && status <= 500;
    if (responseLimit == 0 || (status != 200 && !readMoveError)) return status;
    const int length = http.getSize();
    if (length >= 0 && static_cast<size_t>(length) > responseLimit) return -1;
    BoundedResponse sink(response, responseLimit);
    if (http.writeToStream(&sink) < 0) {
        response.clear();
        return -1;
    }
    return status;
}

}  // namespace amuslate
#endif
