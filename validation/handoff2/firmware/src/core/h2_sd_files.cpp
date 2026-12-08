#include "amuslate/h2_sd_files.h"

#include <algorithm>
#include <array>

namespace amuslate {
namespace {

bool safeName(std::string_view value, size_t limit, bool allowDots) {
    if (value.empty() || value.size() > limit || value.front() == '.' || value.back() == '.' ||
        value.find("..") != value.npos) return false;
    return std::all_of(value.begin(), value.end(), [allowDots](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
               c == '-' || c == '_' || (allowDots && c == '.');
    });
}

bool exportName(std::string_view value) {
    return safeName(value, 48, true) &&
           (value.size() < 5 || value.substr(value.size() - 5) != ".part");
}

std::string exportDirectory(const std::string& account) {
    return "/amuslate/exports/" + account;
}

}  // namespace

Status H2SdFiles::mount() {
    core::ScopedResourceGuard guard(resources_, task_, ResourceId::SdCard);
    return guard.ok() ? backend_.mount() : Status::IoFail;
}

Status H2SdFiles::readContent(const std::string& name, uint32_t offset,
                              uint8_t* data, size_t length) {
    if (!safeName(name, 48, true)) return Status::PathTraversal;
    if (!data || !length || length > kSliceBytes || length > UINT32_MAX - offset) {
        return Status::BadArg;
    }
    core::ScopedResourceGuard guard(resources_, task_, ResourceId::SdCard);
    return guard.ok() ? backend_.read("/amuslate/content/" + name, offset, data, length)
                      : Status::IoFail;
}

Status H2SdFiles::writeExport(const std::string& account, const std::string& name,
                              uint64_t offset, const uint8_t* data, size_t length) {
    if (!safeName(account, kMaxAcctLen, false) || !exportName(name)) return Status::PathTraversal;
    if (!data || !length || length > kSliceBytes) return Status::BadArg;
    if (offset > kMaxExportBytes || length > kMaxExportBytes - offset) return Status::TooLarge;
    core::ScopedResourceGuard guard(resources_, task_, ResourceId::SdCard);
    if (!guard.ok()) return Status::IoFail;

    const auto dir = exportDirectory(account);
    const auto path = dir + "/" + name;
    const auto stage = path + ".part";
    uint32_t bytes = 0;
    auto status = backend_.size(path, bytes);
    if (status == Status::Ok) return Status::BadArg;
    if (status != Status::NotFound) return status;
    if (offset == 0) {
        for (const auto& folder : {std::string("/amuslate"), std::string("/amuslate/exports"), dir}) {
            status = backend_.makeDirectory(folder);
            if (status != Status::Ok) return status;
        }
        status = backend_.remove(stage);
        if (status != Status::Ok && status != Status::NotFound) return status;
    } else {
        status = backend_.size(stage, bytes);
        if (status != Status::Ok) return status;
        if (bytes != offset) return Status::BadVersion;
    }
    status = backend_.append(stage, data, length);
    if (status != Status::Ok) return status;
    status = backend_.size(stage, bytes);
    if (status != Status::Ok) return status;
    if (bytes != offset + length) return Status::BadVersion;

    // The adapter's write count does not prove the staged bytes can be reopened.
    std::array<uint8_t, 512> readback{};
    for (size_t checked = 0; checked < length;) {
        const auto count = std::min(readback.size(), length - checked);
        status = backend_.read(stage, static_cast<uint32_t>(offset + checked), readback.data(), count);
        if (status != Status::Ok) return status;
        if (!std::equal(readback.data(), readback.data() + count, data + checked)) return Status::BadCrc;
        checked += count;
    }
    return Status::Ok;
}

Status H2SdFiles::verify(const std::string& path, uint32_t length, uint32_t expectedCrc) {
    uint32_t actual = 0;
    const auto status = backend_.size(path, actual);
    if (status != Status::Ok) return status;
    if (actual != length) return Status::BadVersion;
    std::array<uint8_t, 512> buffer{};
    uint32_t crc = 0xffffffffU;
    for (uint32_t offset = 0; offset < length;) {
        const auto count = std::min<size_t>(buffer.size(), length - offset);
        const auto read = backend_.read(path, offset, buffer.data(), count);
        if (read != Status::Ok) return read;
        for (size_t i = 0; i < count; ++i) {
            crc ^= buffer[i];
            for (unsigned bit = 0; bit < 8; ++bit) {
                crc = (crc >> 1) ^ ((crc & 1U) ? 0xedb88320U : 0U);
            }
        }
        offset += count;
    }
    return ~crc == expectedCrc ? Status::Ok : Status::BadCrc;
}

Status H2SdFiles::finishExport(const std::string& account, const std::string& name,
                               uint32_t expectedSize, uint32_t expectedCrc) {
    if (!safeName(account, kMaxAcctLen, false) || !exportName(name)) return Status::PathTraversal;
    if (!expectedSize || expectedSize > kMaxExportBytes) return Status::BadArg;
    core::ScopedResourceGuard guard(resources_, task_, ResourceId::SdCard);
    if (!guard.ok()) return Status::IoFail;

    const auto path = exportDirectory(account) + "/" + name;
    auto status = verify(path, expectedSize, expectedCrc);
    if (status != Status::NotFound) return status;
    const auto stage = path + ".part";
    status = verify(stage, expectedSize, expectedCrc);
    if (status != Status::Ok) return status;
    status = backend_.publishNew(stage, path);
    if (status != Status::Ok) return status;
    return verify(path, expectedSize, expectedCrc);
}

}  // namespace amuslate
