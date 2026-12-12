#include "amuslate/h2_pin_retry.h"

#include "amuslate/amuslate_types.h"

#include <algorithm>

namespace amuslate {
namespace {

constexpr size_t kAccountBytes = 36;
constexpr size_t kCountOffset = 4 + kAccountBytes;
constexpr size_t kCrcOffset = kCountOffset + 1;
constexpr size_t kRecordBytes = kCrcOffset + 4;

std::string retryPath(const std::string& account) {
    return "/h2pin_36_" + account + "_retry";
}

uint32_t recordCrc(const std::string& record) {
    return computeCrc32(reinterpret_cast<const uint8_t*>(record.data()), kCrcOffset);
}

}  // namespace

bool isH2PinDigits(std::string_view pin) {
    return (pin.size() == 4 || (pin.size() >= 6 && pin.size() <= 12)) &&
           std::all_of(pin.begin(), pin.end(), [](char digit) {
               return digit >= '0' && digit <= '9';
           });
}

Status H2PinRetryGuard::load(const std::string& account, uint8_t& remaining) {
    const auto path = retryPath(account);
    if (!files_.exists(path)) return Status::AuthRequired;
    std::string record;
    if (!files_.read(path, record, kRecordBytes)) return Status::IoFail;
    if (record.size() != kRecordBytes || record.compare(0, 4, "H2P1") != 0) {
        return Status::Corrupted;
    }
    uint32_t storedCrc = 0;
    for (size_t i = kCrcOffset; i < record.size(); ++i) {
        storedCrc = (storedCrc << 8) | static_cast<uint8_t>(record[i]);
    }
    if (storedCrc != recordCrc(record)) return Status::BadCrc;
    if (record.compare(4, kAccountBytes, account) != 0) return Status::AccountMismatch;
    remaining = static_cast<uint8_t>(record[kCountOffset]);
    return remaining <= kAttempts ? Status::Ok : Status::Corrupted;
}

Status H2PinRetryGuard::save(const std::string& account, uint8_t remaining) {
    const auto admission = storage_.checkAdmission(account, 0, 0, false, false);
    if (admission.code != Status::Ok) return admission.code;
    if (!admission.ok) return Status::IoFail;
    std::string record = "H2P1" + account;
    record.push_back(static_cast<char>(remaining));
    const uint32_t crc = recordCrc(record);
    for (unsigned bytes = 4; bytes > 0; --bytes) {
        record.push_back(static_cast<char>((crc >> ((bytes - 1) * 8)) & 0xffU));
    }
    return durableReplace(files_, retryPath(account), record, kRecordBytes)
        ? Status::Ok : Status::IoFail;
}

Status H2PinRetryGuard::resetAfterVerifiedSignIn(const std::string& account,
                                               const H2PlayerSession& session) {
    if (!isH2PlayerAccountId(account)) return Status::BadArg;
    if (session.isGuestSession() || !session.canAccess(account)) return Status::AuthRequired;
    return save(account, kAttempts);
}

Status H2PinRetryGuard::verifyPin(const std::string& account, std::string_view pin,
                                 IH2PinMatcher& matcher) {
    if (!isH2PlayerAccountId(account) || !isH2PinDigits(pin)) return Status::BadArg;
    if (storage_.journalState() != JournalState::None) return Status::IoFail;
    if (!storage_.isMounted()) return Status::NotMounted;
    if (storage_.isOtaFrozen()) return Status::OtaFreeze;

    uint8_t remaining = 0;
    auto status = load(account, remaining);
    if (status != Status::Ok) return status;
    if (remaining == 0) return Status::AuthRequired;
    status = save(account, static_cast<uint8_t>(remaining - 1));
    if (status != Status::Ok) return status;

    // Every invocation has already consumed a durable attempt. Reset only on
    // a successful comparison, and report failure if that reset cannot commit.
    status = matcher.matchPin(account, pin);
    return status == Status::Ok ? save(account, kAttempts) : status;
}

}  // namespace amuslate
