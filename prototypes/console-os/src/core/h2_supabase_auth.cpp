#include "amuslate/h2_supabase_auth.h"
#include "amuslate/h2_json_reader.h"

#include <ArduinoJson.h>
#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>

namespace amuslate {
namespace {

constexpr size_t kMaxUserResponseBytes = 4096;
constexpr std::string_view alphabet =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

bool readPayload(std::string_view jwt, std::string& payload) {
    if (jwt.size() > kMaxJwtLen) return false;
    const auto first = jwt.find('.');
    if (first == 0 || first == jwt.npos) return false;
    const auto last = jwt.find('.', first + 1);
    if (last == jwt.npos || last == first + 1 || last + 1 == jwt.size()) return false;
    if (jwt.substr(0, first).find_first_not_of(alphabet) != jwt.npos ||
        jwt.substr(last + 1).find_first_not_of(alphabet) != jwt.npos) return false;
    const auto encoded = jwt.substr(first + 1, last - first - 1);
    if (encoded.size() % 4 == 1) return false;
    payload.reserve(encoded.size() * 3 / 4);
    unsigned bits = 0;
    unsigned available = 0;
    for (char character : encoded) {
        const auto position = alphabet.find(character);
        if (position == alphabet.npos) return false;
        bits = (bits << 6) | static_cast<unsigned>(position);
        available += 6;
        if (available >= 8) {
            available -= 8;
            payload.push_back(static_cast<char>(bits >> available));
            bits &= (1U << available) - 1U;
        }
    }
    return bits == 0 && payload.find('\0') == payload.npos;
}

Status authResponse(int status, int expected) {
    if (status == expected) return Status::Ok;
    return status == 401 || status == 403 ? Status::AuthRequired : Status::IoFail;
}

bool validProjectRef(std::string_view ref) {
    return ref.size() == 20 && std::all_of(ref.begin(), ref.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    });
}

std::string_view textField(ArduinoJson::JsonVariantConst value) {
    const auto text = value.as<ArduinoJson::JsonString>();
    return text.isNull() ? std::string_view{} : std::string_view{text.c_str(), text.size()};
}

struct SensitiveString {
    std::string value;
    ~SensitiveString() {
        volatile char* data = value.data();
        for (size_t i = 0; i < value.size(); ++i) data[i] = 0;
    }
};

bool validEmail(std::string_view email) {
    const auto at = email.find('@');
    return email.size() <= 254 && at != email.npos && at > 0 && at + 1 < email.size() &&
           email.find('@', at + 1) == email.npos &&
           std::all_of(email.begin(), email.end(), [](char c) {
               return c >= '!' && c <= '~' && c != '"' && c != '\\';
           });
}

class SensitiveJsonAllocator final : public ArduinoJson::Allocator {
    struct alignas(std::max_align_t) Allocation { size_t size; };

public:
    void* allocate(size_t size) override {
        if (size > 8192 - sizeof(Allocation)) return nullptr;
        auto* allocation = static_cast<Allocation*>(std::malloc(sizeof(Allocation) + size));
        if (!allocation) return nullptr;
        allocation->size = size;
        return allocation + 1;
    }

    void deallocate(void* pointer) override {
        if (!pointer) return;
        auto* allocation = static_cast<Allocation*>(pointer) - 1;
        volatile unsigned char* bytes = static_cast<unsigned char*>(pointer);
        for (size_t i = 0; i < allocation->size; ++i) bytes[i] = 0;
        std::free(allocation);
    }

    void* reallocate(void* pointer, size_t size) override {
        if (!pointer) return allocate(size);
        if (!size) {
            deallocate(pointer);
            return nullptr;
        }
        auto* replacement = allocate(size);
        if (!replacement) return nullptr;
        const auto* allocation = static_cast<Allocation*>(pointer) - 1;
        std::memcpy(replacement, pointer, std::min(size, allocation->size));
        deallocate(pointer);
        return replacement;
    }
};

}  // namespace

H2SupabaseAuth::H2SupabaseAuth(IH2AuthTransport& transport, std::string_view projectRef,
                               std::string_view publishableKey, bool enableReviewedMoveRpc,
                               bool enableReviewedDeviceRevocation, bool enableReviewedDeviceTransfer,
                               bool enableReviewedClaimRecovery)
    : transport_(transport), moveRpcEnabled_(enableReviewedMoveRpc),
      deviceRevocationEnabled_(enableReviewedDeviceRevocation),
      deviceTransferEnabled_(enableReviewedDeviceTransfer),
      claimRecoveryEnabled_(enableReviewedClaimRecovery) {
    constexpr std::string_view prefix = "sb_publishable_";
    if (!validProjectRef(projectRef) || publishableKey.size() <= prefix.size() ||
        publishableKey.size() > 128 || publishableKey.substr(0, prefix.size()) != prefix ||
        publishableKey.find_first_not_of(alphabet) != publishableKey.npos) return;
    issuer_ = "https://" + std::string(projectRef) + ".supabase.co/auth/v1";
    publishableKey_ = publishableKey;
}

uint64_t H2SupabaseAuth::trustedEpochSec() const {
    return transport_.trustedEpochSec();
}

Status H2SupabaseAuth::verifyPlayer(std::string_view credential, H2VerifiedPlayer& player) {
    player = {};
    if (issuer_.empty()) return Status::BadArg;
    if (!trustedEpochSec()) return Status::AuthRequired;
    std::string payload;
    if (!readPayload(credential, payload)) return Status::AuthRequired;

    // Claims are untrusted until Auth accepts this exact bearer over TLS.
    std::string user;
    const auto result = authResponse(transport_.request(H2AuthRequest::GetUser, issuer_ + "/user",
                                     publishableKey_, credential, kMaxUserResponseBytes, user), 200);
    if (result != Status::Ok) return result;
    if (user.empty() || user.size() > kMaxUserResponseBytes ||
        user.find('\0') != user.npos) return Status::Corrupted;

    ArduinoJson::JsonDocument claimFilter;
    for (const auto* field : {"iss", "aud", "sub", "exp", "role", "session_id", "is_anonymous"}) {
        claimFilter[field] = true;
    }
    ArduinoJson::JsonDocument claims;
    if (deserializeJson(claims, payload.data(), payload.size(),
                        ArduinoJson::DeserializationOption::Filter(claimFilter))) {
        return Status::AuthRequired;
    }
    if (!claims["exp"].is<uint64_t>()) return Status::AuthRequired;
    const auto issuer = textField(claims["iss"]);
    const auto subject = textField(claims["sub"]);
    const auto session = textField(claims["session_id"]);
    const auto expires = claims["exp"].as<uint64_t>();
    const uint64_t now = trustedEpochSec();
    if (issuer_ != issuer || textField(claims["aud"]) != "authenticated" ||
        textField(claims["role"]) != "authenticated" || subject.empty() || session.empty() ||
        !claims["is_anonymous"].is<bool>() || claims["is_anonymous"].as<bool>() ||
        !now || expires <= now) return Status::AuthRequired;

    ArduinoJson::JsonDocument userFilter;
    userFilter["id"] = true;
    userFilter["is_anonymous"] = true;
    ArduinoJson::JsonDocument verifiedUser;
    if (deserializeJson(verifiedUser, user.data(), user.size(),
                        ArduinoJson::DeserializationOption::Filter(userFilter))) {
        return Status::Corrupted;
    }
    if (textField(verifiedUser["id"]) != subject || !verifiedUser["is_anonymous"].is<bool>() ||
        verifiedUser["is_anonymous"].as<bool>()) return Status::AuthRequired;
    player.accountId = subject;
    player.expiresAt = expires;
    return Status::Ok;
}

Status H2SupabaseAuth::revokePlayer(std::string_view credential) {
    if (issuer_.empty()) return Status::BadArg;
    std::string payload;
    if (!readPayload(credential, payload) || !trustedEpochSec()) return Status::AuthRequired;
    std::string ignored;
    return authResponse(transport_.request(H2AuthRequest::LogoutLocal, issuer_ + "/logout?scope=local",
                       publishableKey_, credential, 0, ignored), 204);
}

Status H2SupabaseAuth::requestEmailCode(std::string_view email) {
    if (issuer_.empty() || !validEmail(email)) return Status::BadArg;
    if (!trustedEpochSec()) return Status::AuthRequired;
    const auto body = "{\"email\":\"" + std::string(email) + "\",\"create_user\":false}";
    std::string unused;
    return authResponse(transport_.postJson(issuer_ + "/otp", publishableKey_, {}, body, 0, unused), 200);
}

Status H2SupabaseAuth::exchangeEmailCode(std::string_view email, std::string_view code,
                                        std::string& bearer) {
    if (!bearer.empty() || issuer_.empty() || !validEmail(email) ||
        code.size() < 6 || code.size() > 10 ||
        !std::all_of(code.begin(), code.end(), [](char c) { return c >= '0' && c <= '9'; })) {
        return Status::BadArg;
    }
    if (!trustedEpochSec()) return Status::AuthRequired;
    SensitiveString body{"{\"type\":\"email\",\"email\":\""};
    body.value.reserve(320);
    body.value.append(email).append("\",\"token\":\"").append(code).append("\"}");
    SensitiveString response;
    constexpr size_t responseLimit = 8192;
    const int result = transport_.postJson(issuer_ + "/verify", publishableKey_, {},
                                           body.value, responseLimit, response.value);
    if (result != 200) return result == 400 || result == 422
        ? Status::AuthRequired : authResponse(result, 200);
    if (response.value.empty() || response.value.size() > responseLimit) return Status::Corrupted;
    SensitiveJsonAllocator allocator;
    ArduinoJson::JsonDocument parsed(&allocator);
    ArduinoJson::JsonDocument filter;
    filter["access_token"] = true;
    H2JsonReader reader{response.value};
    if (ArduinoJson::deserializeJson(parsed, reader, ArduinoJson::DeserializationOption::Filter(filter)) ||
        !reader.atEnd()) return Status::Corrupted;
    const auto token = textField(parsed["access_token"]);
    if (token.empty() || token.size() > kMaxJwtLen) return Status::Corrupted;
    bearer.assign(token);
    return Status::Ok;
}

int H2SupabaseAuth::submitMove(std::string_view bearer, const std::string& body,
                              std::string& response) {
    response.clear();
    if (!moveRpcEnabled_ || body.size() > kMaxOutboxBytes) return -1;
    return postRpc("amuslate_ttt_move", bearer, body, H2MoveSync::kResponseLimit, response);
}

Status H2SupabaseAuth::requestTicTacToeAssignment(std::string_view bearer, bool cancel,
                                                bool newMatch,
                                                std::string& match) {
    match.clear();
    std::string response;
    const auto* body = cancel ? R"({"p_cancel":true})" :
        newMatch ? R"({"p_new":true})" : "{}";
    const auto result = authResponse(postRpc("amuslate_ttt_matchmake", bearer, body, 256, response), 200);
    if (result != Status::Ok) return result;
    ArduinoJson::JsonDocument reply;
    if (ArduinoJson::deserializeJson(reply, response)) return Status::Corrupted;
    const std::string_view phase = reply["status"] | "";
    if (phase == (cancel ? "cancelled" : "waiting")) return Status::Ok;
    const std::string_view id = reply["match_id"] | "";
    if (phase != "matched" || !isH2CanonicalUuid(id)) return Status::Corrupted;
    match.assign(id);
    return Status::Ok;
}

Status H2SupabaseAuth::readTicTacToeBoard(std::string_view bearer, const std::string& match,
                                        H2TicTacToeBoard& snapshot) {
    if (!isH2CanonicalUuid(match)) return Status::BadArg;
    const std::string body = R"({"p_match_id":")" + match + R"("})";
    std::string response;
    const auto status = authResponse(postRpc("amuslate_ttt_board", bearer, body, 256, response), 200);
    if (status != Status::Ok) return status;
    ArduinoJson::JsonDocument reply;
    H2JsonReader input{response};
    if (ArduinoJson::deserializeJson(reply, input) || !input.atEnd() ||
        reply["match_id"] != match || !reply["version"].is<int32_t>() ||
        !reply["active_seat"].is<uint16_t>() || !reply["seat"].is<uint16_t>() ||
        !reply["completed"].is<bool>()) return Status::Corrupted;
    const std::string_view board = reply["board"] | "";
    const auto version = reply["version"].as<int32_t>();
    const auto activeSeat = reply["active_seat"].as<uint16_t>();
    const auto seat = reply["seat"].as<uint16_t>();
    const auto completed = reply["completed"].as<bool>();
    if (board.size() != 9 || board.find_first_not_of("-XO") != board.npos ||
        version < 1 || version > 10 || activeSeat > 1 || seat > 1) return Status::Corrupted;
    snapshot = {std::string(board), version, activeSeat, seat, completed};
    return Status::Ok;
}

int H2SupabaseAuth::postRpc(const char* name, std::string_view bearer, const std::string& body,
                           size_t limit, std::string& response) {
    if (issuer_.empty() || !trustedEpochSec() || body.empty()) return -1;
    std::string payload;
    if (!readPayload(bearer, payload)) return -1;
    const auto endpoint = issuer_.substr(0, issuer_.size() - sizeof("/auth/v1") + 1) +
                          "/rest/v1/rpc/" + name;
    return transport_.postJson(endpoint, publishableKey_, bearer, body, limit, response);
}

Status H2SupabaseAuth::claimDevice(std::string_view bearer, std::string_view hardwareUid,
                                  std::string_view claimCode, H2DeviceBinding& binding) {
    return requestDeviceBinding("claim_device", bearer, hardwareUid, claimCode, binding);
}

Status H2SupabaseAuth::recoverDeviceClaim(std::string_view bearer, std::string_view hardwareUid,
                                         std::string_view claimCode, H2DeviceBinding& binding) {
    if (!claimRecoveryEnabled_) return Status::AuthRequired;
    return requestDeviceBinding("recover_device_claim", bearer, hardwareUid, claimCode, binding);
}

Status H2SupabaseAuth::requestDeviceBinding(const char* rpc, std::string_view bearer,
                                            std::string_view hardwareUid, std::string_view claimCode,
                                            H2DeviceBinding& binding) {
    if (hardwareUid.size() < 4 || hardwareUid.size() > 128 ||
        claimCode.size() < 16 || claimCode.size() > 256) return Status::BadArg;
    SensitiveString body, response;
    {
        SensitiveJsonAllocator allocator;
        ArduinoJson::JsonDocument request(&allocator);
        request["p_hardware_uid"] = hardwareUid;
        request["p_claim_code"] = claimCode;
        if (request.overflowed() || !serializeJson(request, body.value)) return Status::IoFail;
    }
    const auto status = authResponse(postRpc(rpc, bearer, body.value, 512, response.value), 200);
    if (status != Status::Ok) return status;
    SensitiveJsonAllocator allocator;
    ArduinoJson::JsonDocument reply(&allocator);
    if (response.value.size() > 512 || deserializeJson(reply, response.value)) return Status::Corrupted;
    const auto device = textField(reply["device_id"]);
    const auto token = textField(reply["device_token"]);
    if (!isH2CanonicalUuid(device) || token.size() != binding.deviceToken.size()) return Status::Corrupted;
    binding.device = device;
    std::copy(token.begin(), token.end(), binding.deviceToken.begin());
    return Status::Ok;
}

Status H2SupabaseAuth::setDeviceTracking(std::string_view bearer, std::string_view device, bool enabled) {
    if (!isH2CanonicalUuid(device)) return Status::BadArg;
    ArduinoJson::JsonDocument request;
    request["p_device_id"] = device;
    request["p_enabled"] = enabled;
    std::string body, response;
    if (request.overflowed() || !serializeJson(request, body)) return Status::IoFail;
    return authResponse(postRpc("set_device_location_tracking", bearer, body, 0, response), 204);
}

Status H2SupabaseAuth::revokeDeviceCredential(std::string_view bearer, std::string_view device) {
    if (!deviceRevocationEnabled_) return Status::AuthRequired;
    if (!isH2CanonicalUuid(device)) return Status::BadArg;
    const std::string body = "{\"p_device_id\":\"" + std::string(device) + "\"}";
    std::string response;
    const auto status = authResponse(postRpc("revoke_device_credential", bearer, body, 512, response), 200);
    if (status != Status::Ok) return status;
    ArduinoJson::JsonDocument receipt;
    H2JsonReader reader{response};
    if (response.size() > 512 || response.find('\0') != response.npos ||
        deserializeJson(receipt, reader) || !reader.atEnd() ||
        textField(receipt["device_id"]) != device || !receipt["revoked"].is<bool>() ||
        !receipt["revoked"].as<bool>()) return Status::Corrupted;
    return Status::Ok;
}

Status H2SupabaseAuth::prepareDeviceTransfer(std::string_view bearer, std::string_view device,
                                            std::string_view recipient, std::string_view claimCode) {
    if (!deviceTransferEnabled_) return Status::AuthRequired;
    if (!isH2CanonicalUuid(device) || !isH2CanonicalUuid(recipient) || claimCode.size() != 64) {
        return Status::BadArg;
    }
    SensitiveString body;
    {
        ArduinoJson::JsonDocument request;
        request["p_device_id"] = device;
        request["p_recipient_id"] = recipient;
        request["p_claim_code"] = claimCode;
        if (request.overflowed() || !serializeJson(request, body.value)) return Status::IoFail;
    }
    std::string response;
    const auto status = authResponse(postRpc("prepare_device_transfer", bearer, body.value, 512, response), 200);
    if (status != Status::Ok) return status;
    ArduinoJson::JsonDocument receipt;
    H2JsonReader reader{response};
    if (response.size() > 512 || response.find('\0') != response.npos ||
        deserializeJson(receipt, reader) || !reader.atEnd() ||
        textField(receipt["device_id"]) != device ||
        textField(receipt["transfer_expires_at"]).empty()) return Status::Corrupted;
    return Status::Ok;
}

}  // namespace amuslate
