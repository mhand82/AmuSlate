#pragma once

#include "amuslate/h2_move_sync.h"
#include "amuslate/h2_device_ownership.h"

namespace amuslate {

struct H2TicTacToeBoard {
    std::string board;
    int32_t version = 0;
    uint16_t activeSeat = 0;
    uint16_t seat = 0;
    bool completed = false;
};

enum class H2AuthRequest { GetUser, LogoutLocal };

class IH2AuthTransport {
public:
    virtual ~IH2AuthTransport() = default;
    // TLS must authenticate the requested host. Return a negative value on
    // transport error and bound the response while receiving it.
    virtual int request(H2AuthRequest method, const std::string& url,
                        const std::string& publishableKey, std::string_view bearer,
                        size_t responseLimit, std::string& response) = 0;
    virtual int postJson(const std::string&, const std::string&, std::string_view,
                         const std::string&, size_t, std::string&) { return -1; }
    virtual uint64_t trustedEpochSec() const = 0;
};

class H2SupabaseAuth final : public IH2PlayerAuth, public IH2EmailCodeAuth, public IH2MoveTransport,
                            public IH2DeviceOwnershipApi {
public:
    H2SupabaseAuth(IH2AuthTransport& transport, std::string_view projectRef,
                   std::string_view publishableKey, bool enableReviewedMoveRpc = false,
                   bool enableReviewedDeviceRevocation = false,
                   bool enableReviewedDeviceTransfer = false,
                   bool enableReviewedClaimRecovery = false);
    Status verifyPlayer(std::string_view credential, H2VerifiedPlayer& player) override;
    Status revokePlayer(std::string_view credential) override;
    Status requestEmailCode(std::string_view email) override;
    // Returns a bearer for the normal player verification path. The caller wipes it.
    Status exchangeEmailCode(std::string_view email, std::string_view code,
                             std::string& bearer) override;
    uint64_t trustedEpochSec() const override;
    int submitMove(std::string_view bearer, const std::string& body,
                   std::string& response) override;
    Status requestTicTacToeAssignment(std::string_view bearer, bool cancel, bool newMatch,
                                      std::string& match);
    Status readTicTacToeBoard(std::string_view bearer, const std::string& match,
                             H2TicTacToeBoard& snapshot);
    Status claimDevice(std::string_view playerBearer, std::string_view hardwareUid,
                       std::string_view claimCode, H2DeviceBinding& binding) override;
    Status recoverDeviceClaim(std::string_view playerBearer, std::string_view hardwareUid,
                              std::string_view claimCode, H2DeviceBinding& binding) override;
    Status setDeviceTracking(std::string_view playerBearer, std::string_view device,
                             bool enabled) override;
    Status revokeDeviceCredential(std::string_view playerBearer, std::string_view device) override;
    Status prepareDeviceTransfer(std::string_view playerBearer, std::string_view device,
                                 std::string_view recipient, std::string_view claimCode) override;

private:
    Status requestDeviceBinding(const char* rpc, std::string_view bearer, std::string_view hardwareUid,
                                std::string_view claimCode, H2DeviceBinding& binding);
    int postRpc(const char* name, std::string_view bearer, const std::string& body,
                size_t limit, std::string& response);
    IH2AuthTransport& transport_;
    std::string issuer_;
    std::string publishableKey_;
    bool moveRpcEnabled_;
    bool deviceRevocationEnabled_;
    bool deviceTransferEnabled_;
    bool claimRecoveryEnabled_;
};

}  // namespace amuslate
