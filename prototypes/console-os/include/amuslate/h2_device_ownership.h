#pragma once

#include "amuslate/h2_player_session.h"

namespace amuslate {

struct H2DeviceBinding {
    std::string owner;
    std::string device;
    std::array<char, 64> deviceToken{};
    bool tracking = false;
    bool cleanupPending = false;
    bool hasValidToken() const;
    ~H2DeviceBinding();
};

class IH2DeviceVault {
public:
    virtual ~IH2DeviceVault() = default;
    virtual Status loadDevice(H2DeviceBinding& binding) = 0;
    virtual Status saveDevice(const H2DeviceBinding& binding) = 0;
    virtual Status eraseDevice() = 0;
};

class IH2DeviceOwnershipApi {
public:
    virtual ~IH2DeviceOwnershipApi() = default;
    virtual Status claimDevice(std::string_view playerBearer, std::string_view hardwareUid,
                              std::string_view claimCode, H2DeviceBinding& binding) = 0;
    virtual Status recoverDeviceClaim(std::string_view, std::string_view, std::string_view,
                                      H2DeviceBinding&) { return Status::AuthRequired; }
    virtual Status setDeviceTracking(std::string_view playerBearer, std::string_view device,
                                    bool enabled) = 0;
    virtual Status revokeDeviceCredential(std::string_view playerBearer, std::string_view device) = 0;
    virtual Status prepareDeviceTransfer(std::string_view playerBearer, std::string_view device,
                                         std::string_view recipient, std::string_view claimCode) = 0;
};

class H2DeviceOwnership final {
public:
    H2DeviceOwnership(H2PlayerSession& player, IH2DeviceVault& vault, IH2DeviceOwnershipApi& api)
        : player_(player), vault_(vault), api_(api) {}
    Status claim(std::string_view hardwareUid, std::string_view claimCode);
    Status recoverClaim(std::string_view hardwareUid, std::string_view claimCode);
    Status setTracking(bool enabled);
    Status revoke();
    Status prepareTransfer(std::string_view recipient, std::string_view claimCode);
    Status finishPendingCleanup();
    Status claim(const std::string& actor, std::string_view hardwareUid, std::string_view claimCode);
    Status setTracking(const std::string& actor, bool enabled);
    Status revoke(const std::string& actor);
    Status prepareTransfer(const std::string& actor, std::string_view recipient,
                           std::string_view claimCode);
    bool mayCollectLocation(bool serverConsent, bool lostOrRequested) const;

private:
    std::string_view playerBearer() const;
    Status finishCredentialRemoval(H2DeviceBinding& binding);
    Status bindDevice(const std::string& actor, std::string_view hardwareUid,
                      std::string_view claimCode, bool recover);
    H2PlayerSession& player_;
    IH2DeviceVault& vault_;
    IH2DeviceOwnershipApi& api_;
    bool confirmedTracking_ = false;
};

}  // namespace amuslate
