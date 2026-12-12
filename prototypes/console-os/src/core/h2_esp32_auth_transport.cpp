#include "amuslate/h2_esp32_auth_transport.h"
#include "amuslate/h2_clock_proof.h"
#include "amuslate/h2_memory_diagnostics.h"

#ifdef ARDUINO_ARCH_ESP32
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <sys/time.h>

#include <array>
#include <cstring>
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

bool H2Esp32AuthTransport::bootstrapClock(std::string_view projectRef, const char* publishableKey, const char* clockPublicKey) {
    if (hasTrustedClock()) return true;
    if (!clockPublicKey || !*clockPublicKey || !publishableKey || !*publishableKey || projectRef.size() != 20 ||
        projectRef.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789") != projectRef.npos)
        return false;

    constexpr char hex[] = "0123456789abcdef";
    std::array<uint8_t, kClockNonceLength / 2> challenge{};
    esp_fill_random(challenge.data(), challenge.size());
    std::string nonce;
    for (const auto byte : challenge) {
        nonce.push_back(hex[byte >> 4]);
        nonce.push_back(hex[byte & 15]);
    }
    const auto url = "https://" + std::string(projectRef) +
        ".supabase.co/functions/v1/console-time?nonce=" + nonce;
    const auto started = millis();
    std::string response;
    {
        // Before UTC is available this credential-free channel is untrusted.
        // Only the pinned signature over this boot's random challenge can set UTC.
        WiFiClientSecure tls;
        tls.setInsecure();
        tls.setHandshakeTimeout(5);
        HTTPClient http;
        if (!http.begin(tls, url.c_str())) return false;
        http.setConnectTimeout(3500);
        http.setTimeout(3500);
        http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
        http.addHeader("apikey", publishableKey);
        constexpr size_t responseLimit = 600;
        if (http.GET() != 200 || http.getSize() > int(responseLimit)) return false;
        BoundedResponse sink(response, responseLimit);
        if (http.writeToStream(&sink) < 0 || millis() - started > 10000) return false;
    }
    const auto epoch = verifyClockProof(response, nonce, 1767225600ULL,
        [clockPublicKey](std::string_view message, std::string_view signature) {
            std::array<uint8_t, kClockSignatureLength / 2> bytes{};
            const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
            for (size_t i = 0; i < bytes.size(); ++i)
                bytes[i] = (digit(signature[2 * i]) << 4) | digit(signature[2 * i + 1]);
            std::array<uint8_t, 32> hash{};
            if (mbedtls_sha256_ret(reinterpret_cast<const uint8_t*>(message.data()),
                                   message.size(), hash.data(), 0) != 0) return false;
            mbedtls_pk_context key;
            mbedtls_pk_init(&key);
            const bool verified = mbedtls_pk_parse_public_key(&key,
                reinterpret_cast<const uint8_t*>(clockPublicKey), std::strlen(clockPublicKey) + 1) == 0 &&
                mbedtls_pk_can_do(&key, MBEDTLS_PK_RSA) &&
                mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, hash.data(), hash.size(),
                                  bytes.data(), bytes.size()) == 0;
            mbedtls_pk_free(&key);
            return verified;
        });
    return epoch && installTrustedTime(*epoch);
}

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

bool H2Esp32AuthTransport::hasTrustedClock() const {
    const auto trusted = trustedEpochSec();
    const auto wall = time(nullptr);
    if (!trusted || wall <= 0) return false;
    const auto epoch = static_cast<uint64_t>(wall);
    return epoch <= trusted + 2 && trusted <= epoch + 2;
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

int H2Esp32AuthTransport::postDeviceCheckin(const std::string& url, const std::string& publishableKey,
                                 std::string_view deviceToken, const std::string& body,
                                 size_t responseLimit, std::string& response) {
    if (deviceToken.size() != 64 || deviceToken.find_first_not_of("0123456789abcdef") != deviceToken.npos) {
        response.clear();
        return -1;
    }
    return perform(url, publishableKey, {}, false, &body, responseLimit, response, deviceToken);
}

int H2Esp32AuthTransport::perform(const std::string& url, const std::string& publishableKey,
                                std::string_view bearer, bool get, const std::string* body,
                                size_t responseLimit, std::string& response, std::string_view deviceToken) {
    [[maybe_unused]] const H2MemoryDiagnostics memory("auth_http");
    response.clear();
    if (!caPem_ || !*caPem_ || !hasTrustedClock() || bearer.size() > kMaxJwtLen ||
        url.compare(0, 8, "https://") != 0) return -1;

    const auto path = url.find('/', sizeof("https://") - 1);
    const bool matchRequest = body && deviceToken.empty() && !bearer.empty() &&
        path != std::string::npos &&
        (url.compare(path, std::string::npos, "/rest/v1/rpc/amuslate_ttt_move") == 0 ||
         url.compare(path, std::string::npos, "/rest/v1/rpc/amuslate_ttt_board") == 0);
    serviceMatchConnection(matchRequest);
    if (matchRequest && url.compare(0, path, matchOrigin_) != 0) {
        serviceMatchConnection(false);
        matchOrigin_ = url.substr(0, path);
    }

    WiFiClientSecure localTls;
    HTTPClient localHttp;
    WiFiClientSecure& tls = matchRequest ? matchTls_ : localTls;
    HTTPClient& http = matchRequest ? matchHttp_ : localHttp;
    struct RequestCleanup {
        HTTPClient& http;
        WiFiClientSecure& tls;
        bool keep = false;
        ~RequestCleanup() { if (!keep) tls.stop(); http.end(); }
    } cleanup{http, tls};
    tls.setCACert(caPem_);
    tls.setHandshakeTimeout(8);
    if (!http.begin(tls, url.c_str())) return -1;
    http.setConnectTimeout(5000);
    http.setTimeout(5000);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.setReuse(matchRequest);
    http.addHeader("apikey", publishableKey.c_str());
    if (!deviceToken.empty()) {
        String header;
        if (!header.concat(deviceToken.data(), deviceToken.size())) return -1;
        http.addHeader("x-device-token", header);
        volatile char* bytes = header.begin();
        for (size_t i = 0; i < header.length(); ++i) bytes[i] = 0;
    }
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
    if (matchRequest) {
        cleanup.keep = status == 200;
        matchLastUsed_ = millis();
    }
    return status;
}

void H2Esp32AuthTransport::serviceMatchConnection(bool active) {
    if (matchOrigin_.empty() || (active && millis() - matchLastUsed_ < 12000)) return;
    matchTls_.stop();
    matchHttp_.end();
    matchOrigin_.clear();
}

}  // namespace amuslate
#endif
