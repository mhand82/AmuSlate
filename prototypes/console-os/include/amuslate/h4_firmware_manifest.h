#pragma once

#include "amuslate/h4_image_stage.h"

namespace amuslate {

inline constexpr size_t kH4ManifestBytes = 1024;

class IH4ManifestVerifier {
public:
    virtual ~IH4ManifestVerifier() = default;
    virtual bool verify(std::string_view signedBytes, const uint8_t* signature,
                        size_t signatureBytes) = 0;
};

struct H4VerifiedFirmware {
    H4ImageSpec image;
    uint32_t version;
};

Status readH4FirmwareManifest(std::string_view signedBytes, const uint8_t* signature,
    size_t signatureBytes, IH4ManifestVerifier& verifier, std::string_view target,
    uint32_t currentVersion, uint32_t slotBytes, H4VerifiedFirmware& firmware);

}  // namespace amuslate
