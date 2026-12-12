#pragma once

#include "amuslate/amuslate_config.h"
#include "amuslate/h2_types.h"

#include <array>

namespace amuslate {

using H4Digest = std::array<uint8_t, config::kSha256DigestBytes>;

// Trusted input from the verified manifest and platform's inactive slot.
struct H4ImageSpec {
    uint32_t imageBytes;
    H4Digest sha256;
};

class IH4ImageSource {
public:
    virtual ~IH4ImageSource() = default;
    // Return zero bytes at EOF and never read more than capacity.
    virtual Status read(uint8_t* buffer, size_t capacity, size_t& count) = 0;
};

class IH4ImageDigest {
public:
    virtual ~IH4ImageDigest() = default;
    virtual bool begin() = 0;
    virtual bool update(const uint8_t* bytes, size_t length) = 0;
    virtual bool finish(H4Digest& digest) = 0;
};

class IH4InactiveSlot {
public:
    virtual ~IH4InactiveSlot() = default;
    virtual uint32_t capacity() const = 0;
    virtual Status begin(uint32_t expectedBytes) = 0;
    virtual Status write(const uint8_t* data, size_t length) = 0;
    // Finalize or abort the image write while leaving the selected boot partition alone.
    virtual Status finish() = 0;
    virtual void abort() = 0;
};

Status stageH4Image(const H4ImageSpec& manifest, IH4ImageSource& source, IH4ImageDigest& digest,
                    IH4InactiveSlot& slot, uint8_t* scratch, size_t scratchBytes);

}  // namespace amuslate
