#pragma once

#include "amuslate/h2_types.h"
#include "amuslate/resource_coordinator.h"

namespace amuslate {

class IH2SdBackend {
public:
    virtual ~IH2SdBackend() = default;
    virtual Status mount() = 0;
    virtual Status size(const std::string& path, uint32_t& bytes) = 0;
    virtual Status read(const std::string& path, uint32_t offset, uint8_t* data, size_t length) = 0;
    virtual Status append(const std::string& path, const uint8_t* data, size_t length) = 0;
    virtual Status remove(const std::string& path) = 0;
    virtual Status makeDirectory(const std::string& path) = 0;
    virtual Status publishNew(const std::string& stage, const std::string& path) = 0;
};

class H2SdFiles final {
public:
    static constexpr size_t kSliceBytes = 4096;
    static constexpr uint32_t kMaxExportBytes = 1024 * 1024;
    H2SdFiles(IH2SdBackend& backend, core::ResourceCoordinator& resources, uint32_t task)
        : backend_(backend), resources_(resources), task_(task) {}
    Status mount();
    Status readContent(const std::string& name, uint32_t offset, uint8_t* data, size_t length);
    Status writeExport(const std::string& account, const std::string& name,
                       uint64_t offset, const uint8_t* data, size_t length);
    Status finishExport(const std::string& account, const std::string& name,
                        uint32_t expectedSize, uint32_t expectedCrc);

private:
    Status verify(const std::string& path, uint32_t length, uint32_t crc);
    IH2SdBackend& backend_;
    core::ResourceCoordinator& resources_;
    uint32_t task_;
};

}  // namespace amuslate
