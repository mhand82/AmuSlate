#pragma once
#include <cstddef>
#include <cstdint>

namespace amuslate::config {

// Approved hardware pin assignments (ESP32-WROOM-32D baseline; restored from Rev 2)
inline constexpr int kPinTouchInt = 33;     // Approved GT911 INT (restored from Rev 2 GPIO 27)
inline constexpr int kPinTouchRst = 25;     // Approved GT911 RST (restored from Rev 2 GPIO 26)
inline constexpr int kPinBatteryAdc = 35;   // Approved ADC1_CH7 input-only battery sense pin
inline constexpr int kPinDisplayCs = 5;
inline constexpr int kPinDisplayDc = 17;
inline constexpr int kPinDisplayRst = 16;
inline constexpr int kPinDisplayBusy = 4;
inline constexpr int kPinSdCs = 13;
inline constexpr int kPinSpiMosi = 23;
inline constexpr int kPinSpiMiso = 19;
inline constexpr int kPinSpiSck = 18;
inline constexpr int kPinHapticSda = 21;
inline constexpr int kPinHapticScl = 22;
// No dedicated charger-status GPIO connected in approved baseline; do not assume charging.
inline constexpr int kPinChargerStatusUnconnected = -1;

// Display geometry & native 4-level grayscale (Good Display GDEY075T7-T01 / UC8179)
inline constexpr uint16_t kDisplayWidth = 800U;
inline constexpr uint16_t kDisplayHeight = 480U;
inline constexpr uint8_t kGrayscaleBpp = 2U;
inline constexpr uint16_t kPageRows = 80U;
inline constexpr uint8_t kExpectedGrayscalePages = kDisplayHeight / kPageRows; // 6 pages
inline constexpr size_t kPageGrayscaleBytes =
    (static_cast<size_t>(kDisplayWidth) * kPageRows * kGrayscaleBpp) / 8U; // 16,000 bytes
inline constexpr size_t kTwoPageGrayscaleBytes = kPageGrayscaleBytes * 2U; // 32,000 bytes
inline constexpr size_t kFullGrayscaleBytes =
    (static_cast<size_t>(kDisplayWidth) * kDisplayHeight * kGrayscaleBpp) / 8U; // 96,000 bytes
inline constexpr size_t kFullMonoPlaneBytes =
    (static_cast<size_t>(kDisplayWidth) * kDisplayHeight) / 8U; // 48,000 bytes
inline constexpr uint32_t kDisplayInitTimeoutMs = 5000U;
inline constexpr uint32_t kDisplayRefreshTimeoutMs = 15000U;

// Permitted monochrome partial refresh status zone (strictly bounded, ghosting-aware)
inline constexpr uint16_t kMonoZoneX = 0U;
inline constexpr uint16_t kMonoZoneY = 0U;
inline constexpr uint16_t kMonoZoneW = 160U;
inline constexpr uint16_t kMonoZoneH = 32U;
inline constexpr uint8_t kMonoZoneMaxPartialBeforeFullRefresh = 5U;

// Capacity & memory bounds (ESP32-WROOM-32D non-PSRAM baseline)
inline constexpr size_t kMaxConcurrentMatches = 8U;
inline constexpr size_t kMaxOutboxEntries = 12U;
inline constexpr size_t kProtectedLittleFsReserveBytes = 128U * 1024U; // 131,072 bytes
inline constexpr size_t kLittleFsTotalBytes = 1024U * 1024U;           // 1,048,576 bytes
inline constexpr size_t kLittleFsMetadataOverheadBytes = 64U * 1024U;  // 65,536 bytes conservative metadata/block slack
inline constexpr size_t kMaxPublicGameplayStateBytes = 16U * 1024U;    // 16,384 bytes
inline constexpr size_t kMaxPrivateGameplayStateBytes = 8U * 1024U;    // 8,192 bytes
inline constexpr size_t kScratchArenaUsableBytes = 28672U;             // 28,672 bytes

// Checkpoint header versions & framing constants
inline constexpr uint32_t kCheckpointMagicAmc2 = 0x414D4332U; // "AMC2"
inline constexpr uint32_t kLegacyCheckpointMagicAmcp = 0x414D4350U; // "AMCP" (128-byte legacy)
inline constexpr size_t kCheckpointFrameBytes = 192U;
inline constexpr size_t kLegacyCheckpointFrameBytes = 128U;
inline constexpr uint16_t kCurrentContainerVersion = 2U;
inline constexpr uint16_t kCurrentCheckpointSchemaVersion = 2U;
inline constexpr uint16_t kMinCompatibleCheckpointSchemaVersion = 1U;

// Battery & ADC guardrails
inline constexpr uint16_t kBatteryAdcMinRaw = 100U;
inline constexpr uint16_t kBatteryAdcMaxRaw = 4095U;
inline constexpr uint16_t kBatteryMinSafeMv = 3300U;
inline constexpr uint32_t kBatteryMaxAgeMs = 30000U;

// Auth credential bounds (reject oversized credentials; never truncate silently)
inline constexpr size_t kMaxAccessJwtChars = 1024U;
inline constexpr size_t kMaxRefreshTokenChars = 512U;
inline constexpr size_t kMaxAccountIdChars = 64U;
inline constexpr size_t kMaxMatchIdChars = 40U;
inline constexpr size_t kMaxGameSlugChars = 32U;
inline constexpr size_t kMaxLocalSessionIdChars = 24U;
inline constexpr size_t kMaxActionIdChars = 40U;

// Cryptographic verification bounds (ECDSA P-256 + SHA-256)
inline constexpr size_t kSha256DigestBytes = 32U;
inline constexpr size_t kMaxDerSignatureBytes = 72U; // RFC 3279 P-256 ECDSA DER max length

} // namespace amuslate::config
