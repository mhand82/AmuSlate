#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace amuslate {

inline constexpr std::string_view kClockProofDomain = "AMUSLATE-TIME-V1\n";
inline constexpr size_t kClockNonceLength = 32;
inline constexpr size_t kClockSignatureLength = 512;

inline bool isClockHex(std::string_view value) {
    return value.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

template<class Verify>
std::optional<uint64_t> verifyClockProof(std::string_view response, std::string_view nonce,
                                        uint64_t minimumEpoch, Verify verify) {
    if (nonce.size() != kClockNonceLength || !isClockHex(nonce)) return {};
    if (response.substr(0, kClockProofDomain.size()) != kClockProofDomain) return {};
    const auto challenge = kClockProofDomain.size();
    if (response.substr(challenge, nonce.size()) != nonce) return {};
    const auto separator = challenge + nonce.size();
    if (response.size() <= separator || response[separator] != '\n') return {};
    const auto signatureStart = response.find('\n', separator + 1);
    if (signatureStart == std::string_view::npos) return {};
    const auto epochText = response.substr(separator + 1, signatureStart - separator - 1);
    const auto signature = response.substr(signatureStart + 1);
    if (epochText.size() != 10 || signature.size() != kClockSignatureLength ||
        !isClockHex(signature)) return {};
    uint64_t epoch = 0;
    for (const char digit : epochText) {
        if (digit < '0' || digit > '9') return {};
        epoch = epoch * 10 + static_cast<unsigned>(digit - '0');
    }
    if (epoch < minimumEpoch || !verify(response.substr(0, signatureStart), signature)) return {};
    return epoch;
}

}  // namespace amuslate
