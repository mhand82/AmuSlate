#include "amuslate/h3_device_checkin.h"
#include "amuslate/h2_device_ownership.h"
#include "amuslate/h2_json_reader.h"

#include <ArduinoJson.h>
#include <cstdio>

namespace amuslate {
namespace {

constexpr size_t kMaxObservations = 16;
constexpr size_t kMaxReceiptBytes = 1024;
constexpr size_t kMaxRequestBytes = 2048;

bool isZuluTimestamp(std::string_view value) {
    constexpr std::string_view format = "0000-00-00T00:00:00Z";
    if (value.size() != format.size()) return false;
    for (size_t i = 0; i < format.size(); ++i) {
        if (format[i] == '0' ? value[i] < '0' || value[i] > '9' : value[i] != format[i])
            return false;
    }
    const auto pairAt = [value](size_t offset) {
        return (value[offset] - '0') * 10 + (value[offset + 1] - '0');
    };
    const auto year = pairAt(0) * 100 + pairAt(2);
    const auto month = pairAt(5);
    const auto day = pairAt(8);
    if (!year || month < 1 || month > 12 || day < 1 ||
        pairAt(11) > 23 || pairAt(14) > 59 || pairAt(17) > 59) return false;
    constexpr int daysInMonth[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return day <= daysInMonth[month - 1] + (month == 2 && leap);
}

}  // namespace

Status sendH3Checkin(IH2DeviceVault& vault, IH3CheckinTransport& transport,
    std::string_view projectRef, const std::string& publishableKey,
    const std::string& savedBody, H3CheckinReceipt& receipt) {
    if (projectRef.size() != 20 || projectRef.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyz0123456789") != projectRef.npos || publishableKey.empty())
        return Status::BadArg;
    if (savedBody.empty() || savedBody.size() > kMaxRequestBytes ||
        savedBody.find('\0') != savedBody.npos) return Status::Corrupted;

    H2DeviceBinding binding;
    const auto loaded = vault.loadDevice(binding);
    if (loaded != Status::Ok) return loaded;
    if (!binding.hasValidToken() || !isH2CanonicalUuid(binding.device)) return Status::AuthRequired;

    std::string submission;
    {
        H2JsonReader input{savedBody};
        ArduinoJson::JsonDocument document;
        if (ArduinoJson::deserializeJson(document, input) || !input.atEnd() ||
            !document["scan_completed"].is<bool>() || !document["wifi_aps"].is<ArduinoJson::JsonArrayConst>())
            return Status::Corrupted;
        if (document["device_id"] != binding.device) return Status::AccountMismatch;
        const auto scan = document["wifi_aps"].as<ArduinoJson::JsonArrayConst>();
        if (scan.size() > kMaxObservations || document["scan_completed"].as<bool>() != (scan.size() != 0))
            return Status::Corrupted;
        if (scan.size() && !binding.tracking) return Status::AuthRequired;
        const std::string_view id = document["submission_id"] | "";
        if (!isH2CanonicalUuid(id)) return Status::Corrupted;
        submission.assign(id);
    }

    const auto url = "https://" + std::string(projectRef) + ".supabase.co/functions/v1/device-check-in";
    std::string response;
    const auto http = transport.postDeviceCheckin(url, publishableKey,
        {binding.deviceToken.data(), binding.deviceToken.size()}, savedBody, kMaxReceiptBytes, response);
    if (http == 401 || http == 403) return Status::AuthRequired;
    if (http != 200) return Status::IoFail;
    return readH3CheckinReceipt(response, submission, receipt);
}

Status makeH3CheckinBody(std::string_view deviceId, std::string_view submissionId,
    std::string_view observedAt, std::optional<unsigned> batteryPercent,
    bool localConsent, const H3LocationDirective& directive,
    const H3WifiObservation* observations, size_t count, std::string& body) {
    if (!isH2CanonicalUuid(deviceId) || !isH2CanonicalUuid(submissionId) ||
        !isZuluTimestamp(observedAt) || (batteryPercent && *batteryPercent > 100) ||
        count > kMaxObservations || (count && !observations)) return Status::BadArg;
    if (count && (!localConsent || !directive.consent || (!directive.lost && !directive.pending) ||
                  !isH2CanonicalUuid(directive.id))) return Status::AuthRequired;

    ArduinoJson::JsonDocument document;
    document["device_id"] = deviceId;
    document["submission_id"] = submissionId;
    document["observed_at"] = observedAt;
    if (batteryPercent) document["battery_pct"] = *batteryPercent;
    document["scan_completed"] = count != 0;
    if (count) document["location_directive_id"] = directive.id;
    ArduinoJson::JsonArray scan = document["wifi_aps"].to<ArduinoJson::JsonArray>();
    for (size_t i = 0; i < count; ++i) {
        const auto& observation = observations[i];
        if (observation.rssiDbm < -127 || observation.rssiDbm > 0 ||
            (observation.channel && (*observation.channel < 1 || *observation.channel > 196)))
            return Status::BadArg;
        const auto& bytes = observation.bssid;
        char address[18];
        std::snprintf(address, sizeof(address), "%02x:%02x:%02x:%02x:%02x:%02x",
            unsigned(bytes[0]), unsigned(bytes[1]), unsigned(bytes[2]),
            unsigned(bytes[3]), unsigned(bytes[4]), unsigned(bytes[5]));
        auto entry = scan.add<ArduinoJson::JsonObject>();
        entry["bssid"] = std::string(address);
        entry["rssi_dbm"] = observation.rssiDbm;
        if (observation.channel) entry["channel"] = *observation.channel;
    }
    if (document.overflowed()) return Status::IoFail;
    std::string encoded;
    if (ArduinoJson::serializeJson(document, encoded) != ArduinoJson::measureJson(document))
        return Status::IoFail;
    body = std::move(encoded);
    return Status::Ok;
}

Status readH3CheckinReceipt(std::string_view response, std::string_view submissionId,
                            H3CheckinReceipt& receipt) {
    if (!isH2CanonicalUuid(submissionId)) return Status::BadArg;
    if (response.size() > kMaxReceiptBytes || response.find('\0') != response.npos)
        return Status::Corrupted;
    H2JsonReader input{response};
    ArduinoJson::JsonDocument document;
    if (ArduinoJson::deserializeJson(document, input) || !input.atEnd() ||
        !document["accepted"].is<bool>() || !document["accepted"].as<bool>())
        return Status::Corrupted;
    const auto record = document["receipt"].as<ArduinoJson::JsonObjectConst>();
    const auto directive = document["directives"].as<ArduinoJson::JsonObjectConst>();
    const std::string_view acknowledged = record["submission_id"] | "";
    const std::string_view checkinId = record["checkin_id"] | "";
    const std::string_view directiveId = directive["location_directive_id"] | "";
    if (acknowledged != submissionId || !isH2CanonicalUuid(checkinId) ||
        !isH2CanonicalUuid(directiveId) || !directive["silent"].is<bool>() ||
        !directive["silent"].as<bool>() || !directive["location_tracking_enabled"].is<bool>() ||
        !directive["is_lost"].is<bool>() || !directive["request_location_next_wake"].is<bool>())
        return Status::Corrupted;
    receipt = {std::string(checkinId), {std::string(directiveId),
        directive["location_tracking_enabled"].as<bool>(), directive["is_lost"].as<bool>(),
        directive["request_location_next_wake"].as<bool>()}};
    return Status::Ok;
}

}  // namespace amuslate
