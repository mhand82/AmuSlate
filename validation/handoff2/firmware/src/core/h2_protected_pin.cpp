#include "amuslate/h2_protected_pin.h"
#include "amuslate/h2_memory_diagnostics.h"

#include <algorithm>

namespace amuslate {
namespace {

constexpr std::string_view kMagic = "H2V1";
constexpr size_t kAccountOffset = kMagic.size();
constexpr size_t kAttemptsOffset = kAccountOffset + 36;
constexpr size_t kSaltOffset = kAttemptsOffset + 1;
constexpr size_t kDigestOffset = kSaltOffset + kH2PinSaltBytes;
static_assert(kDigestOffset + kH2PinDigestBytes == kH2ProtectedPinBytes);

template<size_t Size>
struct SensitiveBytes {
    std::array<uint8_t, Size> bytes{};
    ~SensitiveBytes() {
        volatile uint8_t* data = bytes.data();
        for (size_t i = 0; i < Size; ++i) data[i] = 0;
    }
};

}  // namespace

Status H2ProtectedPin::checkStorage() const {
    if (storage_.journalState() != JournalState::None) return Status::IoFail;
    if (!storage_.isMounted()) return Status::NotMounted;
    return storage_.isOtaFrozen() ? Status::OtaFreeze : Status::Ok;
}

Status H2ProtectedPin::enroll(const std::string& account, std::string_view pin,
                              const H2PlayerSession& session) {
    [[maybe_unused]] const H2MemoryDiagnostics diagnostics("pin_enroll");
    if (!isH2PlayerAccountId(account) || !isH2PinDigits(pin)) return Status::BadArg;
    if (session.isGuestSession() || !session.canAccess(account)) return Status::AuthRequired;
    auto status = checkStorage();
    if (status != Status::Ok) return status;

    SensitiveBytes<kH2ProtectedPinBytes> record;
    std::copy(kMagic.begin(), kMagic.end(), record.bytes.begin());
    std::copy(account.begin(), account.end(), record.bytes.begin() + kAccountOffset);
    record.bytes[kAttemptsOffset] = H2PinRetryGuard::kAttempts;
    auto* salt = record.bytes.data() + kSaltOffset;
    status = platform_.randomSalt(salt);
    if (status != Status::Ok) return status;
    status = platform_.derivePin(pin, salt, record.bytes.data() + kDigestOffset);
    if (status != Status::Ok) return status;
    if (!session.canAccess(account)) return Status::AuthRequired;
    return platform_.write(account, record.bytes);
}

Status H2ProtectedPin::verify(const std::string& account, std::string_view pin) {
    [[maybe_unused]] const H2MemoryDiagnostics diagnostics("pin_verify");
    if (!isH2PlayerAccountId(account) || !isH2PinDigits(pin)) return Status::BadArg;
    auto status = checkStorage();
    if (status != Status::Ok) return status;

    SensitiveBytes<kH2ProtectedPinBytes> record;
    status = platform_.read(account, record.bytes);
    if (status == Status::NotFound) return Status::AuthRequired;
    if (status != Status::Ok) return status;
    if (!std::equal(kMagic.begin(), kMagic.end(), record.bytes.begin())) return Status::Corrupted;
    if (!std::equal(account.begin(), account.end(), record.bytes.begin() + kAccountOffset)) {
        return Status::AccountMismatch;
    }
    auto& attempts = record.bytes[kAttemptsOffset];
    if (attempts > H2PinRetryGuard::kAttempts) return Status::Corrupted;
    if (attempts == 0) return Status::AuthRequired;
    --attempts;
    status = platform_.write(account, record.bytes);
    if (status != Status::Ok) return status;

    SensitiveBytes<kH2PinDigestBytes> candidate;
    status = platform_.derivePin(pin, record.bytes.data() + kSaltOffset, candidate.bytes.data());
    if (status != Status::Ok) return status;
    unsigned difference = 0;
    for (size_t i = 0; i < candidate.bytes.size(); ++i) {
        difference |= candidate.bytes[i] ^ record.bytes[kDigestOffset + i];
    }
    if (difference != 0) return Status::AuthRequired;
    attempts = H2PinRetryGuard::kAttempts;
    return platform_.write(account, record.bytes);
}

Status H2ProtectedPin::erase(const std::string& account, const H2PlayerSession& session) {
    if (!isH2PlayerAccountId(account)) return Status::BadArg;
    if (session.isGuestSession() || !session.canAccess(account)) return Status::AuthRequired;
    const auto status = checkStorage();
    return status == Status::Ok ? platform_.erase(account) : status;
}

}  // namespace amuslate
