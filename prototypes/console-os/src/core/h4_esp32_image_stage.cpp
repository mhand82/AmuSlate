#include "amuslate/h4_esp32_image_stage.h"

#ifdef ARDUINO_ARCH_ESP32
#include <cstring>
#include <mbedtls/pk.h>

namespace amuslate {

bool H4Esp32ManifestVerifier::verify(std::string_view signedBytes, const uint8_t* signature,
                                     size_t signatureBytes) {
    if (!publicKey_ || !signature || !signatureBytes || signatureBytes > config::kMaxDerSignatureBytes ||
        signedBytes.empty() || signedBytes.size() > kH4ManifestBytes) return false;
    const auto keyBytes = strnlen(publicKey_, 1024);
    if (!keyBytes || keyBytes == 1024) return false;
    H4Esp32ImageDigest sha256;
    H4Digest hash{};
    if (!sha256.begin() ||
        !sha256.update(reinterpret_cast<const uint8_t*>(signedBytes.data()), signedBytes.size()) ||
        !sha256.finish(hash)) return false;

    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    const bool parsed = mbedtls_pk_parse_public_key(&key,
        reinterpret_cast<const uint8_t*>(publicKey_), keyBytes + 1) == 0;
    auto* ec = parsed && mbedtls_pk_can_do(&key, MBEDTLS_PK_ECDSA) ? mbedtls_pk_ec(key) : nullptr;
    const bool accepted = ec && ec->grp.id == MBEDTLS_ECP_DP_SECP256R1 &&
        mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, hash.data(), hash.size(), signature, signatureBytes) == 0;
    mbedtls_pk_free(&key);
    return accepted;
}

H4Esp32InactiveSlot::H4Esp32InactiveSlot() {
    const auto* running = esp_ota_get_running_partition();
    const auto* candidate = esp_ota_get_next_update_partition(nullptr);
    if (running && candidate && candidate->address != running->address)
        target_ = candidate;
}

Status H4Esp32InactiveSlot::begin(uint32_t expectedBytes) {
    staged_ = false;
    if (open_ || !target_ || !expectedBytes || expectedBytes > capacity()) return Status::BadArg;
    if (esp_ota_begin(target_, expectedBytes, &handle_) != ESP_OK) return Status::IoFail;
    open_ = true;
    return Status::Ok;
}

Status H4Esp32InactiveSlot::write(const uint8_t* data, size_t length) {
    if (!open_ || !data || !length) return Status::BadArg;
    return esp_ota_write(handle_, data, length) == ESP_OK ? Status::Ok : Status::IoFail;
}

Status H4Esp32InactiveSlot::finish() {
    if (!open_) return Status::BadArg;
    open_ = false;
    staged_ = esp_ota_end(handle_) == ESP_OK;
    return staged_ ? Status::Ok : Status::Corrupted;
}

void H4Esp32InactiveSlot::abort() {
    if (!open_) return;
    esp_ota_abort(handle_);
    open_ = false;
    staged_ = false;
}

bool H4Esp32TrialBoot::rollbackProvisioned() const {
#if defined(CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE) && CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
    return bootloaderVerified_;
#else
    return false;
#endif
}

uint32_t H4Esp32TrialBoot::runningOffset() const {
    const auto* running = esp_ota_get_running_partition();
    return running ? running->address : 0;
}

H4OtaTrial H4Esp32TrialBoot::stagedTrial() const {
    return slot_.staged_ && slot_.target_
        ? H4OtaTrial{runningOffset(), slot_.target_->address} : H4OtaTrial{};
}

H4BootImageState H4Esp32TrialBoot::runningState() const {
    const auto* running = esp_ota_get_running_partition();
    if (!running) return H4BootImageState::Unknown;
    if (running->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) return H4BootImageState::Stable;
    esp_ota_img_states_t state{};
    if (esp_ota_get_state_partition(running, &state) != ESP_OK) return H4BootImageState::Unknown;
    switch (state) {
        case ESP_OTA_IMG_VALID: return H4BootImageState::Stable;
        case ESP_OTA_IMG_NEW:
        case ESP_OTA_IMG_PENDING_VERIFY: return H4BootImageState::Trial;
        case ESP_OTA_IMG_INVALID:
        case ESP_OTA_IMG_ABORTED: return H4BootImageState::Rejected;
        default: return H4BootImageState::Unknown;
    }
}

Status H4Esp32TrialBoot::selectStagedImage() {
    if (!rollbackProvisioned() || runningState() != H4BootImageState::Stable) return Status::OtaFreeze;
    if (!slot_.staged_ || !slot_.target_ || slot_.target_->address == runningOffset()) return Status::BadArg;
    return esp_ota_set_boot_partition(slot_.target_) == ESP_OK ? Status::Ok : Status::IoFail;
}

Status H4Esp32TrialBoot::acceptRunningImage() {
    if (!rollbackProvisioned() || runningState() != H4BootImageState::Trial) return Status::OtaFreeze;
    return esp_ota_mark_app_valid_cancel_rollback() == ESP_OK ? Status::Ok : Status::IoFail;
}

Status H4Esp32TrialBoot::requestRollback() {
    if (!rollbackProvisioned()) return Status::OtaFreeze;
    return esp_ota_mark_app_invalid_rollback_and_reboot() == ESP_OK ? Status::Ok : Status::IoFail;
}

}  // namespace amuslate
#endif
