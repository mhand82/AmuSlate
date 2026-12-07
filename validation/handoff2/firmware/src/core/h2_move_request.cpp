#include "amuslate/h2_move_request.h"
#include "amuslate/h2_auth_kernel.h"
#include "amuslate/h2_json_reader.h"
#include "amuslate/h2_memory_diagnostics.h"

#include <ArduinoJson.h>
#include <cstddef>
#include <cstdlib>
#include <utility>

namespace amuslate {
namespace {

constexpr size_t kParserBudget = 20 * 1024;

class BoundedAllocator final : public ArduinoJson::Allocator {
public:
    void* allocate(size_t size) override {
        if (size > kParserBudget - used_) return nullptr;
        auto* allocation = static_cast<Header*>(std::malloc(sizeof(Header) + size));
        if (!allocation) return nullptr;
        allocation->size = size;
        used_ += size;
        return allocation + 1;
    }

    void deallocate(void* pointer) override {
        if (!pointer) return;
        auto* allocation = static_cast<Header*>(pointer) - 1;
        used_ -= allocation->size;
        std::free(allocation);
    }

    void* reallocate(void* pointer, size_t size) override {
        if (!pointer) return allocate(size);
        auto* allocation = static_cast<Header*>(pointer) - 1;
        const auto other = used_ - allocation->size;
        if (size > kParserBudget - other) return nullptr;
        auto* resized = static_cast<Header*>(std::realloc(allocation, sizeof(Header) + size));
        if (!resized) return nullptr;
        resized->size = size;
        used_ = other + size;
        return resized + 1;
    }

private:
    struct alignas(std::max_align_t) Header { size_t size; };
    size_t used_ = 0;
};

struct BodyWriter {
    std::string& body;
    size_t write(uint8_t byte) {
        body.push_back(static_cast<char>(byte));
        return 1;
    }
    size_t write(const uint8_t* data, size_t length) {
        body.append(reinterpret_cast<const char*>(data), length);
        return length;
    }
};

std::string movePrefix(const OutboxItem& item) {
    return "{\"p_match_id\":\"" + item.matchId + "\",\"p_action_id\":\"" + item.actionId +
           "\",\"p_expected_version\":" + std::to_string(item.expectedVersion) +
           ",\"p_next_active_seat\":";
}

Status appendState(std::string_view state, size_t limit, size_t trailingBytes, std::string& body) {
    if (state.size() > limit) return Status::TooLarge;
    if (state.find('\0') != state.npos) return Status::BadArg;
    BoundedAllocator allocator;
    ArduinoJson::JsonDocument document(&allocator);
    H2JsonReader reader{state};
    const auto error = deserializeJson(document, reader);
    if (error == ArduinoJson::DeserializationError::NoMemory) return Status::TooLarge;
    if (error || !document.is<ArduinoJson::JsonObjectConst>() || !reader.atEnd()) return Status::BadArg;
    const auto bytes = measureJson(document);
    const auto required = body.size() + bytes + trailingBytes;
    if (bytes > limit || required > kMaxOutboxBytes) return Status::TooLarge;
    body.reserve(required);
    BodyWriter writer{body};
    return serializeJson(document, writer) == bytes ? Status::Ok : Status::IoFail;
}

}  // namespace

Status makeH2MoveRequest(const Checkpoint& checkpoint, std::string_view actionId,
                         int32_t expectedVersion, uint64_t nowSec, OutboxItem& out) {
    if (!isH2CanonicalUuid(checkpoint.ownerAccountId) ||
        !isH2CanonicalUuid(checkpoint.matchId) || !isH2CanonicalUuid(actionId) ||
        expectedVersion < 0 || checkpoint.activeSeat > UINT8_MAX) return Status::BadArg;
    if (int64_t{expectedVersion} + 1 != checkpoint.stateVersion ||
        checkpoint.ackedCloudVersion > expectedVersion) return Status::BadVersion;

    OutboxItem item;
    item.ownerAccountId = checkpoint.ownerAccountId;
    item.matchId = checkpoint.matchId;
    item.actionId = actionId;
    item.expectedVersion = expectedVersion;
    item.createdEpochSec = nowSec;
    auto& body = item.payloadJson;
    body = movePrefix(item) + std::to_string(checkpoint.activeSeat) + ",\"p_public_state\":";
    constexpr std::string_view privateField = ",\"p_private_state\":";
    constexpr std::string_view nullState = "null";
    const size_t publicTail = privateField.size() + 1 +
                              (checkpoint.privateJson.empty() ? nullState.size() : 0);
    auto status = appendState(checkpoint.publicJson, kMaxPublicBytes, publicTail, body);
    if (status != Status::Ok) return status;
    body += privateField;
    if (checkpoint.privateJson.empty()) {
        body += nullState;
    } else {
        status = appendState(checkpoint.privateJson, kMaxPrivateBytes, 1, body);
        if (status != Status::Ok) return status;
    }
    body += '}';
    if (body.size() > kMaxOutboxBytes) return Status::TooLarge;
    out = std::move(item);
    return Status::Ok;
}

bool readH2MoveRequestSeat(const OutboxItem& item, uint16_t& seat) {
    const auto prefix = movePrefix(item);
    std::string_view body = item.payloadJson;
    if (body.size() > kMaxOutboxBytes || body.substr(0, prefix.size()) != prefix) return false;
    body.remove_prefix(prefix.size());
    const size_t digits = body.find(',');
    if (digits == body.npos || digits == 0 || digits > 3) return false;
    unsigned value = 0;
    for (char digit : body.substr(0, digits)) {
        if (digit < '0' || digit > '9') return false;
        value = value * 10 + static_cast<unsigned>(digit - '0');
    }
    constexpr std::string_view field = ",\"p_public_state\":";
    if (value > UINT8_MAX || body.substr(digits, field.size()) != field) return false;
    seat = static_cast<uint16_t>(value);
    return true;
}

Status H2Kernel::queueMultiplayerMove(const std::string& actor, Checkpoint& checkpoint,
                                    std::string_view actionId, int32_t expectedVersion,
                                    uint64_t nowSec) {
    [[maybe_unused]] const H2MemoryDiagnostics memory("move_queue");
    const auto access = accessStatus(actor);
    if (access != Status::Ok) return access;
    if (actor != checkpoint.ownerAccountId) return Status::AccountMismatch;
    if (session_.isGuestSession()) return Status::AuthRequired;
    OutboxItem request;
    const auto status = makeH2MoveRequest(checkpoint, actionId, expectedVersion, nowSec, request);
    if (status != Status::Ok) return status;
    return saveMoveAndCheckpoint(actor, checkpoint, &request, nowSec);
}

}  // namespace amuslate
