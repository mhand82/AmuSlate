#pragma once

#include "amuslate/h4_firmware_manifest.h"

namespace amuslate {

class IH2SdBackend;
class H2Kernel;
namespace core { class ResourceCoordinator; }

struct H4PackReference {
    std::string_view id;
    uint32_t version;
};

struct H4PackManifest {
    uint32_t bytes;
    H4Digest sha256;
};

bool validH4PackReference(const H4PackReference& reference);

Status readH4PackManifest(std::string_view signedBytes, const uint8_t* signature, size_t signatureBytes,
    IH4ManifestVerifier& verifier, const H4PackReference& reference, uint32_t installedOs,
    uint32_t maxBytes, H4PackManifest& manifest);

// Read-only verification of the exact published revision on the mounted card.
Status verifyH4SdGamePack(IH2SdBackend& backend, core::ResourceCoordinator& resources, uint32_t task,
    const H4PackReference& reference, uint32_t installedOs, uint32_t maxBytes,
    IH4ManifestVerifier& verifier, IH4ImageDigest& digest, uint8_t* scratch, size_t scratchBytes,
    H4PackManifest& verified);

struct H4PackAccess {
    IH2SdBackend& media;
    core::ResourceCoordinator& resources;
    IH4ManifestVerifier& verifier;
    IH4ImageDigest& digest;
    uint8_t* scratch;
    size_t scratchBytes;
    uint32_t task;
    uint32_t installedOs;
    uint32_t maxBytes;
};

struct H4RequiredPack {
    std::string id;
    uint32_t version = 0;
};

inline constexpr size_t kH4PackDiscoveryLimit = 16;

// Return canonical directory names as candidates. Verify the exact signed
// revision before exposing it to gameplay. TooLarge returns a partial scan.
Status discoverH4SdGamePacks(IH2SdBackend& media, core::ResourceCoordinator& resources, uint32_t task,
    std::array<H4RequiredPack, kH4PackDiscoveryLimit>& candidates, size_t& count);

// Install from a local source that can be read while the SD lease is held.
// Before rename, failed writes leave an unpublished stage. After rename,
// success requires readback at the final path. On reinsertion use exact-revision
// verification to check a publication whose readback was interrupted.
Status installH4SdGamePack(const H4PackAccess& access, const H4PackReference& reference,
    std::string_view manifest, const uint8_t* signature, size_t signatureBytes, IH4ImageSource& source);

// Read-only resume gate. A missing pack reports the exact requirement and leaves
// both the on-disk save and the caller's playable checkpoint untouched.
Status loadH4PlayableMatch(H2Kernel& kernel, const std::string& actor, const std::string& match,
    const H4PackAccess* access, Checkpoint& playable, H4RequiredPack& requiredPack);

}  // namespace amuslate
