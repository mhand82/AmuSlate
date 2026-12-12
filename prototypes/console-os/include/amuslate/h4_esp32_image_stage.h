#pragma once

#include "amuslate/h4_image_stage.h"
#include "amuslate/h4_firmware_manifest.h"
#include "amuslate/h4_ota_trial.h"

#ifdef ARDUINO_ARCH_ESP32
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>

namespace amuslate {

class H4Esp32ManifestVerifier final : public IH4ManifestVerifier {
public:
    // Must point to a provisioned, NUL-terminated PEM key that outlives this object.
    explicit H4Esp32ManifestVerifier(const char* publicKey) : publicKey_(publicKey) {}
    bool verify(std::string_view signedBytes, const uint8_t* signature,
                size_t signatureBytes) override;

private:
    const char* publicKey_;
};

class H4Esp32ImageDigest final : public IH4ImageDigest {
public:
    H4Esp32ImageDigest() { mbedtls_sha256_init(&context_); }
    ~H4Esp32ImageDigest() override { mbedtls_sha256_free(&context_); }
    bool begin() override { return mbedtls_sha256_starts_ret(&context_, 0) == 0; }
    bool update(const uint8_t* bytes, size_t length) override {
        return mbedtls_sha256_update_ret(&context_, bytes, length) == 0;
    }
    bool finish(H4Digest& digest) override {
        return mbedtls_sha256_finish_ret(&context_, digest.data()) == 0;
    }
    H4Esp32ImageDigest(const H4Esp32ImageDigest&) = delete;
    H4Esp32ImageDigest& operator=(const H4Esp32ImageDigest&) = delete;

private:
    mbedtls_sha256_context context_{};
};

// This adapter stages the inactive image only. It has no boot-selection API.
class H4Esp32InactiveSlot final : public IH4InactiveSlot {
public:
    H4Esp32InactiveSlot();
    ~H4Esp32InactiveSlot() override { abort(); }
    uint32_t capacity() const override { return target_ ? target_->size : 0; }
    Status begin(uint32_t expectedBytes) override;
    Status write(const uint8_t* data, size_t length) override;
    Status finish() override;
    void abort() override;
    H4Esp32InactiveSlot(const H4Esp32InactiveSlot&) = delete;
    H4Esp32InactiveSlot& operator=(const H4Esp32InactiveSlot&) = delete;

private:
    friend class H4Esp32TrialBoot;
    const esp_partition_t* target_ = nullptr;
    esp_ota_handle_t handle_{};
    bool open_ = false;
    bool staged_ = false;
};

class H4Esp32TrialBoot final : public IH4TrialBoot {
public:
    // Set only after the installed bootloader's rollback behavior is verified.
    H4Esp32TrialBoot(H4Esp32InactiveSlot& slot, bool bootloaderVerified)
        : slot_(slot), bootloaderVerified_(bootloaderVerified) {}
    bool rollbackProvisioned() const override;
    H4OtaTrial stagedTrial() const override;
    uint32_t runningOffset() const override;
    H4BootImageState runningState() const override;
    Status selectStagedImage() override;
    Status acceptRunningImage() override;
    Status requestRollback() override;

private:
    H4Esp32InactiveSlot& slot_;
    bool bootloaderVerified_;
};

}  // namespace amuslate
#endif
