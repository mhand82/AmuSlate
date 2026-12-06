#include "amuslate/h2_player_session.h"

#include <algorithm>
#include <utility>

namespace amuslate {
namespace {

bool lowercaseHex(char character) {
    return (character >= '0' && character <= '9') ||
           (character >= 'a' && character <= 'f');
}

bool guestId(std::string_view account) {
    if (account == "guest") return true;
    if (account.size() <= 6 || account.size() > kMaxAcctLen || account.substr(0, 6) != "guest_") {
        return false;
    }
    return std::all_of(account.begin() + 6, account.end(), [](char character) {
        return (character >= 'a' && character <= 'z') ||
               (character >= '0' && character <= '9') || character == '_' || character == '-';
    });
}

}  // namespace

bool isH2PlayerAccountId(std::string_view account) {
    if (account.size() != 36) return false;
    for (size_t i = 0; i < account.size(); ++i) {
        const bool separator = i == 8 || i == 13 || i == 18 || i == 23;
        if (separator ? account[i] != '-' : !lowercaseHex(account[i])) return false;
    }
    return account != "00000000-0000-0000-0000-000000000000";
}

H2PlayerSession::H2PlayerSession(IH2Storage& storage, IH2PlayerAuth& auth)
    : storage_(storage), auth_(auth) {}

H2PlayerSession::~H2PlayerSession() {
    clearSession();
}

bool H2PlayerSession::trustedTime(uint64_t now) const {
    if (now == 0 || now < lastTrustedTime_) {
        playerLocked_ = true;
        return false;
    }
    lastTrustedTime_ = now;
    return true;
}

Status H2PlayerSession::signIn(std::string_view credential) {
    if (credentialSize_ != 0) return Status::AuthRequired;
    if (credential.size() > credential_.size()) return Status::TooLarge;
    if (credential.empty() || !std::all_of(credential.begin(), credential.end(), [](char c) {
            return c >= '!' && c <= '~';
        })) return Status::BadArg;
    if (!trustedTime(auth_.trustedEpochSec())) return Status::AuthRequired;

    H2VerifiedPlayer verified;
    const auto status = auth_.verifyPlayer(credential, verified);
    if (status != Status::Ok) return status;
    const uint64_t now = auth_.trustedEpochSec();
    if (!trustedTime(now) || !isH2PlayerAccountId(verified.accountId) || verified.expiresAt <= now) {
        return Status::AuthRequired;
    }

    clearSession();
    account_ = std::move(verified.accountId);
    expiresAt_ = verified.expiresAt;
    std::copy(credential.begin(), credential.end(), credential_.begin());
    credentialSize_ = credential.size();
    return Status::Ok;
}

bool H2PlayerSession::canAccess(const std::string& account) const {
    if (account_.empty() || account != account_) return false;
    if (guest_) return true;
    if (playerLocked_ || credentialSize_ == 0) return false;
    const uint64_t now = auth_.trustedEpochSec();
    if (!trustedTime(now) || now >= expiresAt_) {
        playerLocked_ = true;
        return false;
    }
    return true;
}

bool H2PlayerSession::isGuestSession() const {
    return guest_;
}

Status H2PlayerSession::onWake(uint64_t) {
    return canAccess(account_) ? Status::Ok : Status::AuthRequired;
}

Status H2PlayerSession::onSleep() {
    if (!guest_) clearSession();
    return Status::Ok;
}

Status H2PlayerSession::switchAccount(const std::string& account, bool guest,
                                     const std::string& pin, uint64_t, bool failIo) {
    if (failIo) {
        if (guest_) clearSession();
        playerLocked_ = true;
        return Status::IoFail;
    }
    if (credentialSize_ != 0 || !guest || !pin.empty() || !guestId(account)) {
        return Status::AuthRequired;
    }
    if (guest_ && account != account_) return Status::AuthRequired;
    account_ = account;
    guest_ = true;
    return Status::Ok;
}

Status H2PlayerSession::logout(bool keepSaves, bool failIo) {
    const bool mayRemove = !keepSaves && canAccess(account_);
    const auto account = std::move(account_);
    // Lock before asking the backend to revoke. Clear on every return path.
    playerLocked_ = true;
    guest_ = false;
    auto result = Status::Ok;
    if (failIo) {
        result = Status::IoFail;
    } else if (credentialSize_ != 0) {
        result = auth_.revokePlayer({credential_.data(), credentialSize_});
    }
    clearSession();
    if (result != Status::Ok || keepSaves) return result;
    if (!mayRemove) return Status::AuthRequired;
    return storage_.runLifecycleOp(account, account, CleanupOp::RemoveAccountFromConsole);
}

void H2PlayerSession::invalidatePlayer() {
    if (!guest_) clearSession();
}

void H2PlayerSession::clearSession() {
    volatile char* bytes = credential_.data();
    for (size_t i = 0; i < credentialSize_; ++i) bytes[i] = 0;
    credentialSize_ = 0;
    expiresAt_ = 0;
    account_.clear();
    playerLocked_ = false;
    guest_ = false;
}

}  // namespace amuslate
