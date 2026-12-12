#pragma once

#include "amuslate/h4_image_stage.h"

namespace amuslate {

enum class H4Artifact { Manifest, Signature, Firmware };

class IH4ArtifactReader : public IH4ImageSource {
public:
    virtual Status open(std::string_view release, H4Artifact artifact, uint32_t maximumBytes,
                        uint32_t exactBytes, uint32_t deadlineMs) = 0;
    virtual void close() = 0;
};

// Host is provisioned separately. A release ID is a single path segment.
Status makeH4ArtifactUrl(std::string_view host, std::string_view release,
                          H4Artifact kind, std::string& url);

Status checkH4ArtifactResponse(int http, int64_t contentBytes, uint32_t maximumBytes,
    uint32_t exactBytes, std::string_view contentEncoding, std::string_view transferEncoding);

}  // namespace amuslate
