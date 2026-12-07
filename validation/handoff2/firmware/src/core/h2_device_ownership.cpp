#include "amuslate/h2_device_ownership.h"

#include <algorithm>

namespace amuslate {
namespace {
bool deviceTokenValid(const H2DeviceBinding& binding) {
    return !binding.cleanupPending &&
           std::all_of(binding.deviceToken.begin(), binding.deviceToken.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

bool validInput(std::string_view value, size_t minimum, size_t maximum) {
    return value.size() >= minimum && value.size() <= maximum &&
           value.find('\0') == value.npos;
}

bool validTransferCode(std::string_view code) {
    return code.size() == 64 && std::all_of(code.begin(), code.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}
}  // namespace

H2DeviceBinding::~H2DeviceBinding() {
    volatile char* token = deviceToken.data();
    for (size_t i = 0; i < deviceToken.size(); ++i) token[i] = 0;
}

std::string_view H2DeviceOwnership::playerBearer() const {
    return {player_.credential_.data(), player_.credentialSize_};
}

Status H2DeviceOwnership::claim(std::string_view hardwareUid, std::string_view claimCode) {
    return claim(player_.verifiedAccount(), hardwareUid, claimCode);
}

Status H2DeviceOwnership::recoverClaim(std::string_view hardwareUid, std::string_view claimCode) {
    return bindDevice(player_.verifiedAccount(), hardwareUid, claimCode, true);
}

Status H2DeviceOwnership::setTracking(bool enabled) {
    return setTracking(player_.verifiedAccount(), enabled);
}

Status H2DeviceOwnership::revoke() {
    return revoke(player_.verifiedAccount());
}

Status H2DeviceOwnership::prepareTransfer(std::string_view recipient, std::string_view claimCode) {
    return prepareTransfer(player_.verifiedAccount(), recipient, claimCode);
}

Status H2DeviceOwnership::claim(const std::string& actor, std::string_view hardwareUid,
                               std::string_view claimCode) {
    return bindDevice(actor, hardwareUid, claimCode, false);
}

Status H2DeviceOwnership::bindDevice(const std::string& actor, std::string_view hardwareUid,
                                    std::string_view claimCode, bool recover) {
    if (!player_.canAccess(actor) || player_.isGuestSession()) return Status::AuthRequired;
    if (!validInput(hardwareUid, 4, 128) || !validInput(claimCode, 16, 256)) return Status::BadArg;
    H2DeviceBinding binding;
    const auto existing = vault_.loadDevice(binding);
    if (existing == Status::Ok) {
        if (binding.owner != actor) return Status::AccountMismatch;
        return binding.cleanupPending ? Status::IoFail : Status::BadArg;
    }
    if (existing != Status::NotFound) return existing;
    confirmedTracking_ = false;
    const auto result = recover ? api_.recoverDeviceClaim(playerBearer(), hardwareUid, claimCode, binding)
                                : api_.claimDevice(playerBearer(), hardwareUid, claimCode, binding);
    if (result != Status::Ok) return result;
    if (!isH2CanonicalUuid(binding.device) || !deviceTokenValid(binding)) return Status::Corrupted;
    if (!player_.canAccess(actor)) return Status::AuthRequired;
    binding.owner = actor;
    binding.tracking = false;
    return vault_.saveDevice(binding);
}

Status H2DeviceOwnership::setTracking(const std::string& actor, bool enabled) {
    if (!player_.canAccess(actor) || player_.isGuestSession()) return Status::AuthRequired;
    confirmedTracking_ = false;
    H2DeviceBinding binding;
    const auto loaded = vault_.loadDevice(binding);
    if (loaded != Status::Ok) return loaded;
    if (binding.owner != actor) return Status::AccountMismatch;
    if (binding.cleanupPending) return Status::IoFail;
    if (!isH2CanonicalUuid(binding.device) || !deviceTokenValid(binding)) return Status::Corrupted;
    // Persist a conservative local state before either remote transition.
    binding.tracking = false;
    auto result = vault_.saveDevice(binding);
    if (!enabled) {
        // A local write failure must not suppress a known owner's server opt-out.
        const auto remote = api_.setDeviceTracking(playerBearer(), binding.device, false);
        return remote == Status::Ok ? result : remote;
    }
    if (result != Status::Ok) return result;
    result = api_.setDeviceTracking(playerBearer(), binding.device, true);
    if (result != Status::Ok) {
        if ((result == Status::IoFail || result == Status::Corrupted) && player_.canAccess(actor)) {
            // An ambiguous response may still have enabled the server setting.
            api_.setDeviceTracking(playerBearer(), binding.device, false);
        }
        return result;
    }
    if (!player_.canAccess(actor)) return Status::AuthRequired;
    binding.tracking = true;
    result = vault_.saveDevice(binding);
    if (result == Status::Ok) {
        confirmedTracking_ = true;
        return Status::Ok;
    }
    if (!player_.canAccess(actor)) return result;
    const auto rollback = api_.setDeviceTracking(playerBearer(), binding.device, false);
    return rollback == Status::Ok ? result : rollback;
}

Status H2DeviceOwnership::revoke(const std::string& actor) {
    if (!player_.canAccess(actor) || player_.isGuestSession()) return Status::AuthRequired;
    H2DeviceBinding binding;
    const auto loaded = vault_.loadDevice(binding);
    if (loaded != Status::Ok) return loaded;
    if (binding.owner != actor) return Status::AccountMismatch;
    if (!isH2CanonicalUuid(binding.device)) return Status::Corrupted;
    confirmedTracking_ = false;
    if (binding.cleanupPending) return Status::IoFail;
    const auto status = api_.revokeDeviceCredential(playerBearer(), binding.device);
    return status == Status::Ok ? finishCredentialRemoval(binding) : status;
}

Status H2DeviceOwnership::prepareTransfer(const std::string& actor, std::string_view recipient,
                                          std::string_view claimCode) {
    if (!player_.canAccess(actor) || player_.isGuestSession()) return Status::AuthRequired;
    if (!isH2CanonicalUuid(recipient) || recipient == actor || !validTransferCode(claimCode)) {
        return Status::BadArg;
    }
    H2DeviceBinding binding;
    const auto loaded = vault_.loadDevice(binding);
    if (loaded != Status::Ok) return loaded;
    if (binding.owner != actor) return Status::AccountMismatch;
    if (!isH2CanonicalUuid(binding.device)) return Status::Corrupted;
    confirmedTracking_ = false;
    if (binding.cleanupPending) return Status::IoFail;
    const auto status = api_.prepareDeviceTransfer(playerBearer(), binding.device, recipient, claimCode);
    return status == Status::Ok ? finishCredentialRemoval(binding) : status;
}

Status H2DeviceOwnership::finishCredentialRemoval(H2DeviceBinding& binding) {
    binding.deviceToken.fill(0);
    binding.tracking = false;
    binding.cleanupPending = true;
    // An owner-verified retry can erase this marker even after a recipient claims the device.
    // Attempt erasure even if writing the marker fails.
    vault_.saveDevice(binding);
    return vault_.eraseDevice();
}

Status H2DeviceOwnership::finishPendingCleanup() {
    const auto actor = player_.verifiedAccount();
    if (actor.empty()) return Status::AuthRequired;
    H2DeviceBinding binding;
    const auto loaded = vault_.loadDevice(binding);
    if (loaded != Status::Ok) return loaded;
    if (binding.owner != actor) return Status::AccountMismatch;
    if (!binding.cleanupPending) return Status::BadArg;
    if (!isH2CanonicalUuid(binding.device) || binding.tracking ||
        std::any_of(binding.deviceToken.begin(), binding.deviceToken.end(),
                    [](char byte) { return byte != 0; })) return Status::Corrupted;
    confirmedTracking_ = false;
    return vault_.eraseDevice();
}

bool H2DeviceOwnership::mayCollectLocation(bool serverConsent, bool lostOrRequested) const {
    return confirmedTracking_ && serverConsent && lostOrRequested;
}

}  // namespace amuslate
