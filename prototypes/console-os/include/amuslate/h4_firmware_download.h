#pragma once

#include "amuslate/h4_artifact_http.h"
#include "amuslate/h4_firmware_manifest.h"

#include <optional>

namespace amuslate {

struct H4ReleaseRequest {
    std::string_view release;
    std::string_view target;
    uint32_t currentVersion;
    uint32_t timeoutMs;
    // Set from a verified preview when the player approves a specific artifact.
    std::optional<H4VerifiedFirmware> approved = std::nullopt;
};

// Fetch signed metadata only. A later install verifies it again.
Status inspectH4FirmwareRelease(const H4ReleaseRequest& request, IH4ArtifactReader& source,
    IH4ManifestVerifier& verifier, uint32_t slotBytes, H4VerifiedFirmware& release);

// One preparation attempt. Fetches and verifies the signed metadata before
// opening the firmware body or the inactive writer. Boot selection is separate.
Status downloadAndStageH4Firmware(const H4ReleaseRequest& request, IH4ArtifactReader& source,
    IH4ManifestVerifier& verifier, IH4ImageDigest& digest, IH4InactiveSlot& slot,
    uint8_t* scratch, size_t scratchBytes, H4VerifiedFirmware& staged);

}  // namespace amuslate
