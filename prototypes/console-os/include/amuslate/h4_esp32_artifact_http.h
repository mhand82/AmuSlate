#pragma once

#include "amuslate/h4_artifact_http.h"

#ifdef ARDUINO_ARCH_ESP32
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

namespace amuslate {

class H2Esp32AuthTransport;

// Public signed release files use the configured origin without credentials.
class H4Esp32ArtifactHttp final : public IH4ArtifactReader {
public:
    H4Esp32ArtifactHttp(const char* trustedCa, const H2Esp32AuthTransport& clock, std::string host)
        : trustedCa_(trustedCa), clock_(clock), host_(std::move(host)) {}
    ~H4Esp32ArtifactHttp() override { close(); }

    Status open(std::string_view release, H4Artifact artifact, uint32_t maximumBytes,
                uint32_t exactBytes, uint32_t deadlineMs) override;
    Status read(uint8_t* buffer, size_t capacity, size_t& count) override;
    void close() override;
    H4Esp32ArtifactHttp(const H4Esp32ArtifactHttp&) = delete;
    H4Esp32ArtifactHttp& operator=(const H4Esp32ArtifactHttp&) = delete;

private:
    const char* trustedCa_;
    const H2Esp32AuthTransport& clock_;
    const std::string host_;
    WiFiClientSecure tls_;
    HTTPClient http_;
    uint32_t startedMs_ = 0;
    uint32_t deadlineMs_ = 0;
    size_t remaining_ = 0;
    bool active_ = false;
};

}  // namespace amuslate
#endif
