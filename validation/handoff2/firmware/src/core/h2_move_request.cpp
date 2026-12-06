#include "amuslate/h2_move_request.h"
#include "amuslate/h2_auth_kernel.h"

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

struct StateReader {
    std::string_view remaining;
    int read() {
        if (remaining.empty()) return -1;
        const auto byte = static_cast<unsigned char>(remaining.front());
        remaining.remove_prefix(1);
        return byte;
    }
    size_t readBytes(char* data, size_t length) {
        const auto count = remaining.copy(data, length);
        remaining.remove_prefix(count);
        return count;
    }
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

Status appendState(std::string_view state, size_t limit, std::string& body) {
    if (state.size() > limit) return Status::TooLarge;
    if (state.find('\0') != state.npos) return Status::BadArg;
    BoundedAllocator allocator;
    ArduinoJson::JsonDocument document(&allocator);
    StateReader reader{state};
    const auto error = deserializeJson(document, reader);
    if (error == ArduinoJson::DeserializationError::NoMemory) return Status::TooLarge;
    if (error || !document.is<ArduinoJson::JsonObjectConst>() ||
        reader.remaining.find_first_not_of(" \t\r\n") != state.npos) return Status::BadArg;
    const auto bytes = measureJson(document);
    if (bytes > limit || body.size() + bytes >= kMaxOutboxBytes) return Status::TooLarge;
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
    body = "{\"p_match_id\":\"" + item.matchId + "\",\"p_action_id\":\"" + item.actionId +
           "\",\"p_expected_version\":" + std::to_string(expectedVersion) +
           ",\"p_next_active_seat\":" + std::to_string(checkpoint.activeSeat) +
           ",\"p_public_state\":";
    auto status = appendState(checkpoint.publicJson, kMaxPublicBytes, body);
    if (status != Status::Ok) return status;
    body += ",\"p_private_state\":";
    if (checkpoint.privateJson.empty()) {
        body += "null";
    } else {
        status = appendState(checkpoint.privateJson, kMaxPrivateBytes, body);
        if (status != Status::Ok) return status;
    }
    body += '}';
    if (body.size() > kMaxOutboxBytes) return Status::TooLarge;
    out = std::move(item);
    return Status::Ok;
}

Status H2Kernel::queueMultiplayerMove(const std::string& actor, Checkpoint& checkpoint,
                                    std::string_view actionId, int32_t expectedVersion,
                                    uint64_t nowSec) {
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
