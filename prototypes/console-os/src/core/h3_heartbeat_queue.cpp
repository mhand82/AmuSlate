#include "amuslate/h3_heartbeat_queue.h"

#include "amuslate/amuslate_types.h"
#include "amuslate/h2_device_ownership.h"
#include "amuslate/h2_durable_files.h"
#include "amuslate/h2_json_reader.h"

#include <ArduinoJson.h>
#include <cstdio>
#include <ctime>
#include <limits>

namespace amuslate {
namespace {

constexpr auto kPath = "/h3heartbeat";
constexpr std::string_view kMagic = "H3H1";
constexpr size_t kUuidBytes = 36;
constexpr size_t kHeaderBytes = kMagic.size() + 2 * kUuidBytes;
constexpr size_t kCrcBytes = 4;
constexpr size_t kRecordLimit = 512;
// Match the reviewed v2 receipt retention window.
constexpr uint64_t kReplaySeconds = 14U * 24U * 60U * 60U;

Status loadBinding(IH2DeviceVault& vault, H2DeviceBinding& binding) {
    const auto status = vault.loadDevice(binding);
    if (status != Status::Ok) return status;
    if (!binding.hasValidToken() || !isH2CanonicalUuid(binding.owner) ||
        !isH2CanonicalUuid(binding.device)) return Status::AuthRequired;
    return Status::Ok;
}

uint32_t crc(std::string_view bytes) {
    return computeCrc32(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

Status readRecord(H2DurableFiles& files, const H2DeviceBinding& binding, std::string& record) {
    if (!files.exists(kPath)) return Status::NotFound;
    if (!files.read(kPath, record, kRecordLimit)) return Status::IoFail;
    if (record.size() <= kHeaderBytes + kCrcBytes || record.compare(0, kMagic.size(), kMagic) != 0)
        return Status::Corrupted;
    const size_t payloadBytes = record.size() - kCrcBytes;
    uint32_t expected = 0;
    for (size_t i = payloadBytes; i < record.size(); ++i)
        expected = (expected << 8) | static_cast<uint8_t>(record[i]);
    if (expected != crc(std::string_view(record).substr(0, payloadBytes))) return Status::BadCrc;
    if (record.compare(kMagic.size(), kUuidBytes, binding.owner) != 0 ||
        record.compare(kMagic.size() + kUuidBytes, kUuidBytes, binding.device) != 0)
        return Status::AccountMismatch;
    return Status::Ok;
}

bool formatUtc(std::time_t epoch, std::array<char, 21>& output) {
    std::tm utc{};
#ifdef _WIN32
    if (gmtime_s(&utc, &epoch) != 0) return false;
#else
    if (!gmtime_r(&epoch, &utc)) return false;
#endif
    const auto formatted = std::snprintf(output.data(), output.size(),
        "%04d-%02d-%02dT%02d:%02d:%02dZ", utc.tm_year + 1900, utc.tm_mon + 1,
        utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec);
    return formatted == static_cast<int>(output.size() - 1);
}

bool expiredHeartbeat(std::string_view record, std::string_view oldestReplay) {
    if (oldestReplay.size() != 20) return false;
    H2JsonReader input{record.substr(kHeaderBytes, record.size() - kHeaderBytes - kCrcBytes)};
    ArduinoJson::JsonDocument json;
    if (ArduinoJson::deserializeJson(json, input) || !input.atEnd()) return false;
    const auto value = json["observed_at"].as<ArduinoJson::JsonString>();
    return !value.isNull() && value.size() == oldestReplay.size() &&
        std::string_view(value.c_str(), value.size()) < oldestReplay;
}

}  // namespace

Status makeH3WakeIdentity(uint64_t trustedEpochSec, const std::array<uint8_t, 16>& entropy,
                          H3WakeIdentity& identity) {
    constexpr uint64_t lastSupportedSecond = 253402300799;
    if (!trustedEpochSec) return Status::AuthRequired;
    if (trustedEpochSec > lastSupportedSecond ||
        trustedEpochSec > static_cast<uint64_t>(std::numeric_limits<std::time_t>::max()))
        return Status::BadArg;
    H3WakeIdentity prepared;
    if (!formatUtc(static_cast<std::time_t>(trustedEpochSec), prepared.observedAt)) return Status::BadArg;
    if (trustedEpochSec >= kReplaySeconds &&
        !formatUtc(static_cast<std::time_t>(trustedEpochSec - kReplaySeconds), prepared.oldestReplay))
        return Status::BadArg;

    auto bytes = entropy;
    bytes[6] = (bytes[6] & 0x0f) | 0x40;
    bytes[8] = (bytes[8] & 0x3f) | 0x80;
    constexpr char hex[] = "0123456789abcdef";
    size_t output = 0;
    for (size_t i = 0; i < bytes.size(); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) prepared.submissionId[output++] = '-';
        prepared.submissionId[output++] = hex[bytes[i] >> 4];
        prepared.submissionId[output++] = hex[bytes[i] & 0x0f];
    }
    identity = prepared;
    return Status::Ok;
}

H3WakeAction H3WakeWindow::poll(uint32_t nowMs, bool connected, bool trustedClock, bool resourcesReady) {
    if (finished_ || nowMs - startMs_ >= waitMs_) {
        finished_ = true;
        return H3WakeAction::Finished;
    }
    if (!connected || !trustedClock || !resourcesReady) return H3WakeAction::Wait;
    finished_ = true;
    return H3WakeAction::Attempt;
}

Status H3HeartbeatQueue::enqueue(std::string_view submissionId, std::string_view observedAt,
                                 std::optional<unsigned> batteryPercent) {
    return put(submissionId, observedAt, batteryPercent, false, {});
}

Status H3HeartbeatQueue::put(std::string_view submissionId, std::string_view observedAt,
                             std::optional<unsigned> batteryPercent, bool keepCurrent,
                             std::string_view oldestReplay) {
    H2DeviceBinding binding;
    const auto status = loadBinding(vault_, binding);
    if (status != Status::Ok) return status;
    std::string existing;
    const auto pending = readRecord(files_, binding, existing);
    const bool expired = keepCurrent && pending == Status::Ok && expiredHeartbeat(existing, oldestReplay);
    if (keepCurrent && pending == Status::Ok && !expired) return Status::Ok;
    const bool previousBinding = keepCurrent && pending == Status::AccountMismatch;
    if (pending != Status::Ok && pending != Status::NotFound && !previousBinding) return pending;
    std::string body;
    const auto encoded = makeH3CheckinBody(binding.device, submissionId, observedAt,
        batteryPercent, false, {}, nullptr, 0, body);
    if (encoded != Status::Ok) return encoded;

    std::string record(kMagic);
    record.append(binding.owner).append(binding.device).append(body);
    const auto checksum = crc(record);
    for (int shift = 24; shift >= 0; shift -= 8)
        record.push_back(static_cast<char>((checksum >> shift) & 0xff));

    if (pending == Status::Ok && !expired) return existing == record ? Status::Ok : Status::NoSpace;
    uint64_t total = 0;
    uint64_t used = 0;
    if (!files_.capacity(total, used) || used > total) return Status::IoFail;
    if (total - used < kLittleFsReserveBytes + kRecordLimit) return Status::NoSpace;
    return durableReplace(files_, kPath, record, kRecordLimit) ? Status::Ok : Status::IoFail;
}

Status H3HeartbeatQueue::sendNext(IH3CheckinTransport& transport, std::string_view projectRef,
                                  const std::string& publishableKey, H3CheckinReceipt& receipt) {
    H2DeviceBinding binding;
    const auto status = loadBinding(vault_, binding);
    if (status != Status::Ok) return status;
    std::string record;
    const auto pending = readRecord(files_, binding, record);
    if (pending != Status::Ok) return pending;
    const auto body = record.substr(kHeaderBytes, record.size() - kHeaderBytes - kCrcBytes);
    H3CheckinReceipt received;
    const auto sent = sendH3Checkin(vault_, transport, projectRef, publishableKey, body, received);
    if (sent != Status::Ok) return sent;
    if (!files_.remove(kPath)) return Status::IoFail;
    receipt = std::move(received);
    return Status::Ok;
}

Status H3HeartbeatQueue::ensurePending(std::string_view submissionId, std::string_view observedAt,
                                      std::optional<unsigned> batteryPercent, std::string_view oldestReplay) {
    return put(submissionId, observedAt, batteryPercent, true, oldestReplay);
}

Status runH3WakeHeartbeat(H3HeartbeatQueue& queue, core::ResourceCoordinator& resources,
    IH3CheckinTransport& transport, std::string_view projectRef, const std::string& publishableKey,
    const H3WakeHeartbeat& wake, H3CheckinReceipt& receipt) {
    const core::ScopedResourceGuard fileLease(resources, wake.taskId, ResourceId::LittleFs);
    if (!fileLease.ok()) return Status::IoFail;
    const auto queued = queue.ensurePending(wake.submissionId, wake.observedAt, wake.batteryPercent,
                                            wake.oldestReplay);
    if (queued != Status::Ok) return queued;
    if (!wake.networkReady) return Status::IoFail;
    const core::ScopedResourceGuard radioLease(resources, wake.taskId, ResourceId::RadioWifi,
                                               wake.battery, wake.nowMs);
    if (!radioLease.ok()) return Status::IoFail;
    return queue.sendNext(transport, projectRef, publishableKey, receipt);
}

}  // namespace amuslate
