#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "amuslate/amuslate_hal.h"
#include "amuslate/uc8179_grayscale_transport.h"
#include "amuslate/h2_sign_in_keypad.h"
#include "amuslate/resource_coordinator.h"
#include "amuslate/scratch_buffer_arena.h"
#include "amuslate/amuslate_types.h"

using namespace amuslate;
using namespace amuslate::hal;
using namespace amuslate::core;
using namespace amuslate::mem;

namespace {

struct MockSpi final : SpiTransport {
    std::array<int, 4> controls{};
    int reset = -1;
    bool begin(int cs, int dc, int rst, int busy) override {
        controls = {cs, dc, rst, busy};
        return true;
    }
    bool writeCommand(uint8_t) override { return true; }
    std::vector<uint8_t> planes[2];
    int activePlane{-1};
    int failPage{-1};
    bool sequential = false;
    int failPlane{-1};
    std::vector<uint8_t> sequentialStarts;
    bool usesSequentialGrayscalePlanes() const override { return sequential; }
    bool beginSequentialGrayscalePlane(uint8_t plane) override {
        sequentialStarts.push_back(plane);
        activePlane = plane;
        return plane != failPlane;
    }
    bool beginGrayscalePlanePage(uint8_t page, uint8_t plane) override {
        activePlane = plane;
        return page != failPage;
    }
    bool writeData(const uint8_t* data, size_t len) override {
        if (activePlane >= 0) planes[activePlane].insert(planes[activePlane].end(), data, data+len);
        return true;
    }
    bool waitBusy(uint32_t) override { return true; }
    void hardwareReset(int pin) override { reset = pin; }
};

struct MockI2c final : I2cTransport {
    std::vector<int> steps;
    bool probeAddress(uint8_t addr) override {
        steps.push_back(addr);
        return addr == 0x5D || addr == 0x5A;
    }
    bool writeReg(uint8_t, uint8_t, const uint8_t*, size_t) override { return true; }
    bool readReg(uint8_t, uint8_t, uint8_t* out, size_t len) override {
        std::memset(out, 0, len);
        return true;
    }
    bool readReg16(uint8_t addr, uint16_t reg, uint8_t* out, size_t len) override {
        assert(addr == 0x5D && reg == 0x814e && len == 1);
        steps.push_back(reg);
        *out = 0;
        return true;
    }
    void setPinLevel(int pin, bool high) override { steps.push_back(pin * 2 + high); }
    void setPinInput(int pin) override { steps.push_back(-pin); }
    bool readPinLevel(int) const override { return false; }
    void delayMs(uint32_t ms) override { steps.push_back(1000 + ms); }
};

struct MockAdc final : AdcDriver {
    int rawValue{2400};
    bool configure(const AdcConfig& cfg) override { return cfg.calibrated; }
    int readRaw(int) const override { return rawValue; }
};

struct MockSleep final : SleepDriver {
    bool applyWakeConfig(const WakeConfig& cfg) override {
        return cfg.touchWakeEnabled || cfg.timerWakeEnabled;
    }
    bool deepSleepNow() override { return true; }
};

} // namespace

namespace {
struct Uc8179TestBus final : SpiTransport {
    std::vector<uint8_t> commands;
    std::vector<size_t> bytes;
    unsigned starts = 0;
    bool failLsb = false;
    bool ready = true;
    bool begin(int, int, int, int) override { ++starts; return true; }
    bool writeCommand(uint8_t command) override {
        commands.push_back(command);
        bytes.push_back(0);
        return true;
    }
    bool writeData(const uint8_t*, size_t len) override {
        if (failLsb && commands.back() == 0x13) return false;
        bytes.back() += len;
        return true;
    }
    bool waitBusy(uint32_t) override { return ready; }
    void hardwareReset(int) override {}
};

void testUc8179Planes() {
    Uc8179TestBus raw;
    Uc8179GrayscaleTransport absent(raw, nullptr);
    Gdey075T7DisplayHal missingSetup(&absent);
    assert(missingSetup.init() == DisplayResult::HardwareError && raw.starts == 0);
    Uc8179GrayscaleTransport panel(raw, [](SpiTransport& bus) {
        // Sentinel stands in for panel-specific setup in this test.
        return bus.writeCommand(0xAA);
    });
    Gdey075T7DisplayHal screen(&panel);
    assert(screen.init() == DisplayResult::Ok);
    assert((raw.commands == std::vector<uint8_t>{0xAA}));
    assert(!panel.beginSequentialGrayscalePlane(1) && !panel.writeCommand(0x12));
    raw.failLsb = true;
    assert(renderH2SignInKeypad(screen, 2) == DisplayResult::HardwareError);
    assert((raw.commands == std::vector<uint8_t>{0xAA, 0x10, 0x13}));
    assert(!panel.writeCommand(0x12) && screen.fullRefreshCounter() == 0);
    raw.failLsb = false;
    assert(renderH2SignInKeypad(screen, 2) == DisplayResult::Ok);
    assert((raw.commands == std::vector<uint8_t>{0xAA, 0x10, 0x13, 0x10, 0x13, 0x12}));
    assert((raw.bytes == std::vector<size_t>{0, 48000, 0, 48000, 48000, 0}));
    raw.ready = false;
    assert(renderH2SignInKeypad(screen, 0) == DisplayResult::HardwareError);
    const size_t beforeRetry = raw.commands.size();
    assert(renderH2SignInKeypad(screen, 0) == DisplayResult::HardwareError);
    assert(raw.commands.size() == beforeRetry);
    raw.ready = true;
    assert(panel.waitBusy(1));
    assert(renderH2SignInKeypad(screen, 0) == DisplayResult::Ok);
    std::puts("H2_UC8179_PLANE_COMMANDS_PASS");
}
} // namespace

int main() {
    testUc8179Planes();
    MockI2c i2c;
    Gt911TouchHal touchReset(&i2c);
    assert(!touchReset.init(25, 25) && i2c.steps.empty());
    assert(touchReset.init(33, 25));
    assert((i2c.steps == std::vector<int>{50, 1020, 66, 1002, 51, 1060, -33, 0x5D, 0x814e}));
    std::puts("H2_GT911_RESET_SEQUENCE_PASS");
    // 1. Incomplete grayscale frame must NOT commit
    MockSpi spi;
    Gdey075T7DisplayHal disp(&spi, {101, 102, 103, 104});
    assert(disp.init() == DisplayResult::Ok);
    assert((spi.controls == std::array<int, 4>{101, 102, 103, 104}));
    assert(spi.reset == 103);
    std::puts("H2_EXPLICIT_DISPLAY_PINS_PASS");
    assert(disp.beginGrayscaleFrame() == DisplayResult::Ok);
    std::vector<uint8_t> page(config::kPageGrayscaleBytes, 0xAAU);
    assert(disp.submitGrayscalePage(0U, page.data(), page.size()) == DisplayResult::Ok);
    assert(disp.submitGrayscalePage(0U, page.data(), page.size()) == DisplayResult::DuplicatePage);
    assert(disp.submitGrayscalePage(6U, page.data(), page.size()) == DisplayResult::OutOfBounds);
    const DisplayResult commitIncomplete = disp.commitGrayscaleFrame();
    assert(commitIncomplete == DisplayResult::IncompleteFrame);
    assert(disp.cancelGrayscaleFrame() == DisplayResult::Ok);
    spi.planes[0].clear(); spi.planes[1].clear();
    std::fill(page.begin(), page.end(), 0x1BU); // 00 01 10 11
    assert(disp.beginGrayscaleFrame() == DisplayResult::Ok);
    for (uint8_t i=0; i<6; ++i) assert(disp.submitGrayscalePage(i, page.data(), page.size()) == DisplayResult::Ok);
    assert(spi.planes[0].size() == 48000U && spi.planes[1].size() == 48000U);
    for (auto v : spi.planes[0]) assert(v == 0x33U);
    for (auto v : spi.planes[1]) assert(v == 0x55U);
    assert(disp.commitGrayscaleFrame() == DisplayResult::Ok);
    std::puts("REV5_GRAYSCALE_LOGICAL_PLANES_PASSED");
    assert(!disp.isFrameInProgress());
    assert(disp.submittedPageMask() == 0U);

    spi.planes[0].clear(); spi.planes[1].clear();
    assert(renderH2SignInKeypad(disp, 11) == DisplayResult::InvalidArgument);
    assert(renderH2SignInKeypad(disp, 2) == DisplayResult::Ok);
    assert(spi.planes[0].size() == 48000U && spi.planes[1].size() == 48000U);
    for (const auto& plane : spi.planes) {
        assert(plane[106 * 100 + 10] == 0x00U);  // First masked digit.
        assert(plane[106 * 100 + 16] == 0xFFU);  // Third digit is absent.
    }
    assert(spi.planes[0][168 * 100 + 10] == 0xFFU);
    assert(spi.planes[1][168 * 100 + 10] == 0x00U);
    const std::vector<uint8_t> expectedMsb = spi.planes[0];
    const std::vector<uint8_t> expectedLsb = spi.planes[1];
    spi.failPage = 3;
    assert(renderH2SignInKeypad(disp, 0) == DisplayResult::HardwareError);
    assert(!disp.isFrameInProgress() && disp.submittedPageMask() == 0U);
    assert(disp.fullRefreshCounter() == 2U);
    spi.failPage = -1;
    assert(renderH2SignInKeypad(disp, 0) == DisplayResult::Ok);
    constexpr char keys[] = "1234567890\b\r";
    for (uint16_t row = 0; row < 3; ++row) {
        for (uint16_t col = 0; col < 4; ++col) {
            const TouchPoint point{static_cast<uint16_t>(80 + col * 160),
                                   static_cast<uint16_t>(168 + row * 80), 0};
            assert(static_cast<char>(h2SignInKey({TouchEvent::Kind::Press, point})) == keys[row * 4 + col]);
            assert(h2SignInKey({TouchEvent::Kind::Move, point}) == H2SignInKey::None);
            assert(h2SignInKey({TouchEvent::Kind::Release, point}) == H2SignInKey::None);
        }
    }
    assert(h2SignInKey({TouchEvent::Kind::Press, {224, 168, 0}}) == H2SignInKey::None);
    assert(h2SignInKey({TouchEvent::Kind::Press, {80, 232, 0}}) == H2SignInKey::None);
    std::puts("H2_SIGN_IN_KEYPAD_PASS");

    spi.sequential = true;
    spi.failPlane = 1;
    spi.planes[0].clear(); spi.planes[1].clear();
    assert(renderH2SignInKeypad(disp, 2) == DisplayResult::HardwareError);
    assert(disp.fullRefreshCounter() == 3U && !disp.isFrameInProgress());
    assert(spi.planes[0] == expectedMsb && spi.planes[1].empty());
    spi.failPlane = -1;
    spi.planes[0].clear(); spi.planes[1].clear();
    assert(renderH2SignInKeypad(disp, 2) == DisplayResult::Ok);
    assert((spi.sequentialStarts == std::vector<uint8_t>{0, 1, 0, 1}));
    assert(spi.planes[0] == expectedMsb && spi.planes[1] == expectedLsb);
    assert(disp.fullRefreshCounter() == 4U && !disp.isFrameInProgress());
    std::puts("H2_SEQUENTIAL_GRAYSCALE_PASS");

    // 2. Invalid battery must NOT allow wake/radio sync
    ResourceCoordinator coord;
    coord.setOwnerTask(1U);
    BatteryReading invalidBatt{};
    invalidBatt.valid = false;
    const bool invalidBatteryWakeAllowed = coord.canAcquire(1U, ResourceId::RadioWifi, &invalidBatt, 1000U);
    assert(!invalidBatteryWakeAllowed);

    // 3. Invalid ADC configuration must NOT produce valid battery reading
    MockAdc adc;
    MockSleep sleep;
    Esp32PowerHal power(&adc, &sleep);
    AdcConfig badCfg{};
    badCfg.pin = config::kPinBatteryAdc;
    badCfg.calibrated = false;
    assert(!power.configureAdc(badCfg));
    const BatteryReading badReading = power.readBattery(1000U);
    assert(!badReading.valid);

    // 4. Deterministic 192-byte CheckpointFrameHeader serialization & corruption detection
    ActiveMatchCheckpoint cp{};
    cp.containerVersion = config::kCurrentContainerVersion;
    cp.checkpointSchemaVersion = config::kCurrentCheckpointSchemaVersion;
    cp.gameStateSchemaVersion = 3U;
    cp.flags = 0x0001U;
    cp.matchVersion = 42U;
    cp.topology = GameplayTopology::TurnBasedAsync;
    cp.turnState = TurnState::LocalTurn;
    cp.lifecycle = MatchLifecycle::Active;
    cp.syncState = SyncState::PendingSync;
    cp.publicStateLen = 512U;
    cp.privateStateLen = 128U;
    std::strcpy(cp.accountId, "acct-1234-5678");
    std::strcpy(cp.matchId, "match-9999");
    std::strcpy(cp.gameSlug, "chess");
    std::strcpy(cp.localSessionId, "sess-abc-01");

    std::array<uint8_t, config::kCheckpointFrameBytes> encoded{};
    assert(encodeCheckpointFrame(cp, encoded));
    // Verify big-endian magic "AMC2" at offset 0..3
    assert(encoded[0] == 0x41U && encoded[1] == 0x4DU && encoded[2] == 0x43U && encoded[3] == 0x32U);

    ActiveMatchCheckpoint decoded{};
    assert(decodeCheckpointFrame(encoded.data(), encoded.size(), decoded, "acct-1234-5678", "match-9999") == FrameDecodeStatus::Ok);
    assert(decoded.matchVersion == 42U);
    assert(decoded.gameStateSchemaVersion == 3U);
    assert(std::strcmp(decoded.gameSlug, "chess") == 0);
    assert(std::strcmp(decoded.localSessionId, "sess-abc-01") == 0);

    // Account & match identity mismatch rejected
    assert(decodeCheckpointFrame(encoded.data(), encoded.size(), decoded, "other-acct", "match-9999") == FrameDecodeStatus::IdentityMismatch);
    assert(decodeCheckpointFrame(encoded.data(), encoded.size(), decoded, "acct-1234-5678", "other-match") == FrameDecodeStatus::IdentityMismatch);

    // Single-bit corruption detected by CRC32
    auto corrupted = encoded;
    corrupted[135] ^= 0x01U;
    assert(decodeCheckpointFrame(corrupted.data(), corrupted.size(), decoded) == FrameDecodeStatus::CrcMismatch);

    // Non-terminated string rejected (construct valid CRC with non-zero byte at end of gameSlug)
    auto badStr = encoded;
    std::memset(badStr.data() + 132U, 'X', config::kMaxGameSlugChars);
    badStr[188] = badStr[189] = badStr[190] = badStr[191] = 0U;
    const uint32_t badStrCrc = computeCrc32(badStr.data(), 188U);
    badStr[188] = static_cast<uint8_t>((badStrCrc >> 24) & 0xFFU);
    badStr[189] = static_cast<uint8_t>((badStrCrc >> 16) & 0xFFU);
    badStr[190] = static_cast<uint8_t>((badStrCrc >> 8) & 0xFFU);
    badStr[191] = static_cast<uint8_t>(badStrCrc & 0xFFU);
    assert(decodeCheckpointFrame(badStr.data(), badStr.size(), decoded) == FrameDecodeStatus::StringNotTerminatedOrOverflow);

    // Legacy 128-byte "AMCP" frame explicitly flagged for migration
    std::array<uint8_t, config::kLegacyCheckpointFrameBytes> legacy128{};
    legacy128[0] = 0x41U; legacy128[1] = 0x4DU; legacy128[2] = 0x43U; legacy128[3] = 0x50U;
    assert(decodeCheckpointFrame(legacy128.data(), legacy128.size(), decoded) == FrameDecodeStatus::Legacy128DetectedRequiresMigration);

    // 5. Safe legacy JSON migration & account isolation
    const char* legacyJson = R"({"match_id":"m-77","game_slug":"uno","version":9,"public_state":{"top":"R5"},"private_state":{"hand":["B2"]}})";
    ActiveMatchCheckpoint migrated{};
    const char* pubSlice = nullptr;
    const char* privSlice = nullptr;
    size_t pubLen = 0U, privLen = 0U;
    assert(migrateLegacyJsonCheckpoint(legacyJson, std::strlen(legacyJson), "acct-1234-5678", "uno",
                                       migrated, pubSlice, pubLen, privSlice, privLen));
    assert(migrated.matchVersion == 9U);
    assert(std::strcmp(migrated.matchId, "m-77") == 0);
    assert(std::strcmp(migrated.gameSlug, "uno") == 0);
    assert(pubLen == 12U && privLen == 15U);

    // 6. Storage admission & pending OTA health-validation freeze
    StorageUsageSnapshot usage{};
    usage.usedLittleFsBytes = 200U * 1024U;
    usage.activeMatchCount = 2U;
    usage.activeOutboxCount = 1U;
    usage.otaPendingHealthValidation = true;
    assert(evaluateCheckpointStorageAdmission(usage, 1024U, 256U, false, false, 0U, true) == StorageAdmissionStatus::OtaPendingHealthFreeze);
    usage.otaPendingHealthValidation = false;
    assert(evaluateCheckpointStorageAdmission(usage, 1024U, 256U, false, true, 512U, false) == StorageAdmissionStatus::Admitted);
    // Exceeding protected reserve rejected
    usage.usedLittleFsBytes = 820U * 1024U;
    assert(evaluateCheckpointStorageAdmission(usage, 16384U, 8192U, true, true, 4096U, false) == StorageAdmissionStatus::ProtectedReserveViolation);

    usage = StorageUsageSnapshot{};
    assert(evaluateCheckpointStorageAdmission(usage, 1U, 0U, false, true, SIZE_MAX, false) == StorageAdmissionStatus::ProtectedReserveViolation);
    usage.usedLittleFsBytes = SIZE_MAX;
    usage.systemAndCredentialBytes = 1U;
    assert(evaluateCheckpointStorageAdmission(usage, 1U, 0U, false, false, 0U, false) == StorageAdmissionStatus::ProtectedReserveViolation);
    assert(computeCrc32(reinterpret_cast<const uint8_t*>("123456789"), 9U) == 0xCBF43926U);
    std::puts("REV5_BATCH3_ADMISSION_AND_CRC_TESTS_PASSED");
    // 7. Scratch arena double borrow & scrubbing
    ScratchBufferArena arena;
    ScratchBufferArena::Lease l1{}, l2{};
    assert(arena.acquire(1U, ArenaLeaseKind::CheckpointSerialization, 1024U, l1));
    assert(!arena.acquire(1U, ArenaLeaseKind::OutboxSerialization, 1024U, l2));
    assert(arena.release(1U, l1, true));
    assert(!l1.active);

    // Revision 5: stale copied lease must not release a newer borrow.
    assert(arena.acquire(1U, ArenaLeaseKind::CheckpointSerialization, 32U, l1));
    auto stale = l1;
    l1.data[0] = 0xAA;
    assert(!arena.acquire(1U, ArenaLeaseKind::CheckpointSerialization, 32U, l1));
    assert(arena.release(1U, l1, false));
    assert(arena.acquire(1U, ArenaLeaseKind::CheckpointSerialization, 32U, l2));
    assert(l2.data[0] == 0U);
    assert(!arena.release(1U, stale));
    assert(arena.release(1U, l2));
    ResourceCoordinator bus;
    ResourceToken touch{}, haptic{};
    assert(bus.acquire(1U, ResourceId::TouchI2c, touch) == ResourceResult::Ok);
    assert(bus.acquire(1U, ResourceId::HapticI2c, haptic) == ResourceResult::Conflict);
    assert(bus.release(1U, touch) == ResourceResult::Ok);
    assert(bus.acquire(1U, ResourceId::TouchI2c, touch) == ResourceResult::Ok);
    auto staleResource = touch;
    bus.releaseAllForTask(1U);
    ResourceToken fresh{};
    assert(bus.acquire(1U, ResourceId::TouchI2c, fresh) == ResourceResult::Ok);
    assert(bus.release(1U, staleResource) == ResourceResult::NotAcquired);
    bus.setOwnerTask(2U);
    assert(bus.ownerTask() == 1U);
    ResourceCoordinator other;
    ResourceToken otherToken{};
    assert(other.acquire(1U, ResourceId::TouchI2c, otherToken) == ResourceResult::Ok);
    assert(other.release(1U, fresh) == ResourceResult::NotAcquired);
    assert(bus.release(1U, fresh) == ResourceResult::Ok);
    assert(other.release(1U, otherToken) == ResourceResult::Ok);
    std::puts("REV5_BATCH2_RESOURCE_TESTS_PASSED");
    std::puts("REV5_BATCH1_REGRESSIONS_PASSED");
    // 8. Approved pin assignments preserved
    assert(config::kPinTouchInt == 33);
    assert(config::kPinTouchRst == 25);
    assert(config::kPinBatteryAdc == 35);

    std::printf("incomplete frame commit=%d\n", commitIncomplete == DisplayResult::Ok ? 1 : 0);
    std::printf("invalid battery wake allowed=%d\n", invalidBatteryWakeAllowed ? 1 : 0);
    std::printf("invalid ADC simulated valid=%d\n", badReading.valid ? 1 : 0);
    std::printf("ALL_REV3_DIAGNOSTIC_TESTS_PASSED\n");
    return 0;
}
