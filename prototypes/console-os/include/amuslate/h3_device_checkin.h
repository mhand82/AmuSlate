#pragma once

#include "amuslate/h2_types.h"

#include <array>
#include <optional>

namespace amuslate {

struct H3LocationDirective {
    std::string id;
    bool consent = false;
    bool lost = false;
    bool pending = false;
};

struct H3WifiObservation {
    std::array<uint8_t, 6> bssid{};
    int rssiDbm = 0;
    std::optional<unsigned> channel;
};

struct H3CheckinReceipt {
    std::string checkinId;
    H3LocationDirective directive;
};

class IH2DeviceVault;

class IH3CheckinTransport {
public:
    virtual ~IH3CheckinTransport() = default;
    virtual int postDeviceCheckin(const std::string& url, const std::string& publishableKey,
        std::string_view deviceToken, const std::string& body, size_t responseLimit,
        std::string& response) = 0;
};

// The caller supplies the immutable saved request and handles its durable acknowledgment.
Status sendH3Checkin(IH2DeviceVault& vault, IH3CheckinTransport& transport,
    std::string_view projectRef, const std::string& publishableKey,
    const std::string& savedBody, H3CheckinReceipt& receipt);

// Use an already assigned submission UUID and preserve the resulting bytes for retry.
// The local consent flag must come from the device's current verified binding.
Status makeH3CheckinBody(std::string_view deviceId, std::string_view submissionId,
    std::string_view observedAt, std::optional<unsigned> batteryPercent,
    bool localConsent, const H3LocationDirective& directive,
    const H3WifiObservation* observations, size_t count, std::string& body);

// Only accept an exact submission match and validated current directives.
Status readH3CheckinReceipt(std::string_view response, std::string_view submissionId,
                            H3CheckinReceipt& receipt);

}  // namespace amuslate
