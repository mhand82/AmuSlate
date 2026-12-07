#include "amuslate/h2_supabase_auth.h"

#include <cassert>
#include <ctime>
#include <iostream>

using namespace amuslate;

namespace {
constexpr std::string_view subject = "bd387e3d-a470-490b-acd6-83d050f87ca1";
constexpr std::string_view ref = "abcdefghijklmnopqrst";
constexpr std::string_view issuer = "https://abcdefghijklmnopqrst.supabase.co/auth/v1";
constexpr std::string_view key = "sb_publishable_fixture";

std::string token(std::string_view json) {
    constexpr std::string_view alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string encoded;
    unsigned bits = 0;
    unsigned available = 0;
    for (unsigned char byte : json) {
        bits = (bits << 8) | byte;
        available += 8;
        while (available >= 6) {
            available -= 6;
            encoded.push_back(alphabet[(bits >> available) & 63]);
        }
    }
    if (available) encoded.push_back(alphabet[(bits << (6 - available)) & 63]);
    return "fixture." + encoded + ".signature";
}

std::string claims(std::string_view iss = issuer, std::string_view audience = "authenticated",
                   std::string_view role = "authenticated", int expiry = 200, bool anonymous = false) {
    return "{\"iss\":\"" + std::string(iss) + "\",\"aud\":\"" + std::string(audience) +
           "\",\"role\":\"" + std::string(role) + "\",\"sub\":\"" + std::string(subject) +
           "\",\"session_id\":\"fixture\",\"exp\":" + std::to_string(expiry) +
           ",\"is_anonymous\":" + (anonymous ? "true}" : "false}");
}

class TestTransport final : public IH2AuthTransport {
public:
    int status = 200;
    uint64_t now = 100;
    unsigned calls = 0;
    std::string expectedBearer;
    std::string codeResponse;
    std::string user = "{\"id\":\"" + std::string(subject) + "\",\"is_anonymous\":false}";
    H2AuthRequest lastRequest = H2AuthRequest::GetUser;

    int request(H2AuthRequest method, const std::string& url, const std::string& publishableKey,
                std::string_view bearer, size_t limit, std::string& response) override {
        ++calls;
        lastRequest = method;
        assert(publishableKey == key);
        assert(bearer == expectedBearer);
        if (method == H2AuthRequest::GetUser) {
            assert(url == std::string(issuer) + "/user" && limit == 4096);
            response = user;
        } else {
            assert(url == std::string(issuer) + "/logout?scope=local" && limit == 0);
        }
        return status;
    }
    uint64_t trustedEpochSec() const override { return now; }
    int postJson(const std::string& url, const std::string& publishableKey,
                 std::string_view bearer, const std::string& body,
                 size_t limit, std::string& response) override {
        if (url == std::string(issuer) + "/otp") {
            assert(publishableKey == key && bearer.empty() && limit == 0);
            assert(body == R"({"email":"fixture@example.com","create_user":false})");
            return status;
        }
        if (url == std::string(issuer) + "/verify") {
            assert(publishableKey == key && bearer.empty() && limit == 8192);
            assert(body == R"({"type":"email","email":"fixture@example.com","token":"012345"})");
            response = codeResponse;
            return status;
        }
        ++calls;
        assert(publishableKey == key && bearer == expectedBearer);
        if (url == "https://abcdefghijklmnopqrst.supabase.co/rest/v1/rpc/claim_device" ||
            url == "https://abcdefghijklmnopqrst.supabase.co/rest/v1/rpc/recover_device_claim") {
            assert(limit == 512 && body == R"({"p_hardware_uid":"fixture-hardware","p_claim_code":"fixture-code-one"})");
            response = "{\"device_id\":\"" + std::string(subject) +
                       "\",\"device_token\":\"" + std::string(64, 'a') + "\"}";
        } else if (url == "https://abcdefghijklmnopqrst.supabase.co/rest/v1/rpc/set_device_location_tracking") {
            assert(limit == 0 && body == "{\"p_device_id\":\"" + std::string(subject) + "\",\"p_enabled\":true}");
            response.clear();
        } else if (url == "https://abcdefghijklmnopqrst.supabase.co/rest/v1/rpc/revoke_device_credential") {
            assert(limit == 512 && body == "{\"p_device_id\":\"" + std::string(subject) + "\"}");
            response = "{\"device_id\":\"" + std::string(subject) + "\",\"revoked\":true}";
        } else if (url == "https://abcdefghijklmnopqrst.supabase.co/rest/v1/rpc/prepare_device_transfer") {
            assert(limit == 512 && body.find("\"p_claim_code\":") != std::string::npos);
            response = "{\"device_id\":\"" + std::string(subject) +
                       "\",\"transfer_expires_at\":\"2026-12-06T12:30:00Z\"}";
        } else {
            assert(url == "https://abcdefghijklmnopqrst.supabase.co/rest/v1/rpc/submit_move");
            assert(body == "{}" && limit == H2MoveSync::kResponseLimit);
            response = "{}";
        }
        return status;
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--issued-player") {
        TestTransport transport;
        std::string account;
        assert(std::getline(std::cin, transport.expectedBearer));
        assert(std::getline(std::cin, transport.user));
        assert(std::getline(std::cin, account));
        transport.now = static_cast<uint64_t>(std::time(nullptr));
        H2SupabaseAuth auth(transport, ref, key);
        if (std::getline(std::cin, transport.codeResponse)) {
            std::string bearer;
            assert(auth.exchangeEmailCode("fixture@example.com", "012345", bearer) == Status::Ok);
            assert(bearer == transport.expectedBearer);
        }
        H2VerifiedPlayer player;
        assert(auth.verifyPlayer(transport.expectedBearer, player) == Status::Ok);
        assert(player.accountId == account && player.expiresAt > transport.now);
        transport.now = player.expiresAt;
        assert(auth.verifyPlayer(transport.expectedBearer, player) == Status::AuthRequired);
        std::cout << "H2_ISSUED_PLAYER_ADAPTER_PASS\n";
        return 0;
    }
    TestTransport transport;
    H2SupabaseAuth auth(transport, ref, key);
    H2VerifiedPlayer player;
    const auto valid = token(claims());
    assert(auth.requestEmailCode("fixture@example.com") == Status::Ok);
    assert(auth.requestEmailCode("bad\"email@example.com") == Status::BadArg);
    std::string bearer;
    assert(auth.exchangeEmailCode("fixture@example.com", "invalid", bearer) == Status::BadArg);
    transport.status = 403;
    assert(auth.exchangeEmailCode("fixture@example.com", "012345", bearer) == Status::AuthRequired);
    assert(bearer.empty());
    transport.status = 200;
    transport.codeResponse = R"({"refresh_token":"discard"})";
    assert(auth.exchangeEmailCode("fixture@example.com", "012345", bearer) == Status::Corrupted);
    transport.codeResponse = "{\"access_token\":\"" + valid + "\",\"refresh_token\":\"discard\"}";
    assert(auth.exchangeEmailCode("fixture@example.com", "012345", bearer) == Status::Ok);
    assert(bearer == valid);
    transport.expectedBearer = valid;
    assert(auth.verifyPlayer(valid, player) == Status::Ok);
    assert(player.accountId == subject && player.expiresAt == 200);
    transport.status = 401;
    assert(auth.verifyPlayer(valid, player) == Status::AuthRequired);
    assert(player.accountId.empty() && player.expiresAt == 0);
    transport.status = -1;
    assert(auth.verifyPlayer(valid, player) == Status::IoFail);
    transport.status = 200;
    for (const auto& claim : {claims("https://wrong.invalid"), claims(issuer, "service_role"),
                              claims(issuer, "authenticated", "service_role"),
                              claims(issuer, "authenticated", "authenticated", 100),
                              claims(issuer, "authenticated", "authenticated", 200, true)}) {
        transport.expectedBearer = token(claim);
        assert(auth.verifyPlayer(transport.expectedBearer, player) == Status::AuthRequired);
    }

    auto invalidExpiry = claims();
    const auto expiryField = invalidExpiry.find("\"exp\":200");
    assert(expiryField != std::string::npos);
    invalidExpiry.replace(expiryField, sizeof("\"exp\":200") - 1,
                          "\"exp\":\"99999999999999999999999999999\"");
    transport.expectedBearer = token(invalidExpiry);
    assert(auth.verifyPlayer(transport.expectedBearer, player) == Status::AuthRequired);

    transport.expectedBearer = valid;
    transport.user = "{\"id\":\"other\",\"is_anonymous\":false}";
    assert(auth.verifyPlayer(valid, player) == Status::AuthRequired);
    transport.user = "{\"id\":\"" + std::string(subject) + "\",\"is_anonymous\":true}";
    assert(auth.verifyPlayer(valid, player) == Status::AuthRequired);
    transport.user = std::string(4097, 'a');
    assert(auth.verifyPlayer(valid, player) == Status::Corrupted);
    transport.user = "{";
    assert(auth.verifyPlayer(valid, player) == Status::Corrupted);
    auto calls = transport.calls;
    assert(auth.verifyPlayer("not-a-jwt", player) == Status::AuthRequired);
    assert(auth.verifyPlayer(valid + ".extra", player) == Status::AuthRequired);
    transport.now = 0;
    assert(auth.verifyPlayer(valid, player) == Status::AuthRequired);
    H2SupabaseAuth invalidProject(transport, "abc.example.invalid", key);
    assert(invalidProject.verifyPlayer(valid, player) == Status::BadArg);
    H2SupabaseAuth invalidKey(transport, ref, "legacy-or-privileged-key");
    assert(invalidKey.verifyPlayer(valid, player) == Status::BadArg);
    assert(transport.calls == calls);

    transport.now = 100;
    transport.status = 204;
    assert(auth.revokePlayer(valid) == Status::Ok);
    assert(transport.lastRequest == H2AuthRequest::LogoutLocal);
    transport.status = 500;
    assert(auth.revokePlayer(valid) == Status::IoFail);
    std::string reply;
    calls = transport.calls;
    assert(auth.submitMove(valid, "{}", reply) == -1 && transport.calls == calls);
    H2SupabaseAuth candidate(transport, ref, key, true);
    transport.status = 200;
    assert(candidate.submitMove(valid, "{}", reply) == 200 && reply == "{}");
    H2DeviceBinding device;
    assert(auth.claimDevice(valid, "fixture-hardware", "fixture-code-one", device) == Status::Ok);
    assert(device.device == subject && device.deviceToken.front() == 'a');
    calls = transport.calls;
    assert(auth.recoverDeviceClaim(valid, "fixture-hardware", "fixture-code-one", device) ==
           Status::AuthRequired && transport.calls == calls);
    H2SupabaseAuth recovery(transport, ref, key, false, false, false, true);
    assert(recovery.recoverDeviceClaim(valid, "fixture-hardware", "fixture-code-one", device) ==
           Status::Ok);
    transport.status = 204;
    assert(auth.setDeviceTracking(valid, subject, true) == Status::Ok);
    assert(auth.revokeDeviceCredential(valid, subject) == Status::AuthRequired);
    H2SupabaseAuth revocation(transport, ref, key, false, true);
    transport.status = 200;
    assert(revocation.revokeDeviceCredential(valid, subject) == Status::Ok);
    const std::string code(64, 'a');
    assert(auth.prepareDeviceTransfer(valid, subject, subject, code) == Status::AuthRequired);
    H2SupabaseAuth transfer(transport, ref, key, false, false, true);
    assert(transfer.prepareDeviceTransfer(valid, subject,
           "bd387e3d-a470-490b-acd6-83d050f87ca2", code) == Status::Ok);
    std::cout << "H2_SUPABASE_AUTH_CONTRACT_PASS\n";
}
