#include "amuslate/h2_esp32_auth_transport.h"
#include "amuslate/esp32_i2c_transport.h"
#include "amuslate/esp32_display_spi.h"
#include "amuslate/uc8179_grayscale_transport.h"
#include "amuslate/h2_esp32_console.h"
#include "amuslate/h2_esp32_pin_store.h"
#include "amuslate/h2_esp32_sd.h"
#include "amuslate/amuslate_config.h"
#include "amuslate/h2_littlefs_files.h"
#include "amuslate/h2_persistent_storage.h"

// CI-only entry point. It deliberately has no credentials, trust anchor, or
// network setup. This image is a compiler/linker probe, not console firmware.
namespace {
amuslate::H2LittleFsFiles files;
amuslate::H2Esp32PinStore pinStore;
amuslate::core::ResourceCoordinator resources;
amuslate::H2Esp32Sd card(SPI, amuslate::config::kPinSdCs);
amuslate::H2SdFiles sd(card, resources, 1);
amuslate::H2PersistentStorage storage(files, &pinStore, &sd);
amuslate::H2Esp32AuthTransport transport(nullptr);
amuslate::H2SupabaseAuth auth(transport, {}, {});
amuslate::H2PlayerSession session(storage, auth);
amuslate::H2Kernel kernel(storage, session);
amuslate::H2MoveSync moveSync(kernel, session, auth);
amuslate::H2DeviceOwnership ownership(session, pinStore, auth);
amuslate::H2ProtectedPin protectedPin(storage, pinStore);
}

void setup() {
    amuslate::hal::Esp32DisplaySpi displayBus(SPI, {-1, -1, -1, 0, false, 0, 0});
    displayBus.begin(-1, -1, -1, -1);  // The probe configures no physical pins.
    displayBus.writeCommand(0);
    amuslate::hal::Uc8179GrayscaleTransport controller(displayBus, nullptr);
    controller.begin(-1, -1, -1, -1);
    controller.beginSequentialGrayscalePlane(0);
    amuslate::hal::Esp32I2cTransport touchBus(Wire);
    touchBus.begin(-1, -1);  // Deliberately refuse default pins on this compile/link probe.
    touchBus.probeAddress(0x5D);
    amuslate::H2Esp32Console console(storage, nullptr, {}, {}, {true, true, true, true}, &pinStore, &pinStore);
    std::string credential;
    console.requestEmailCode("fixture@example.com");
    console.submitEmailCode("fixture@example.com", credential);
    auto signIn = console.createSignInScreen();
    signIn.begin("fixture@example.com");
    signIn.onTouch({amuslate::TouchEvent::Kind::Press, {80, 168, 0}});
    signIn.cancel();
    console.sessionControls().submitPlayerCredential(credential);
    console.enrollPin(credential);
    console.removePin();
    console.sessionControls().signOut();
    console.sendNextMove("00000000-0000-0000-0000-000000000001");
    console.pollMoveSync("00000000-0000-0000-0000-000000000001", 0);
    if (auto* device = console.deviceControls()) {
        device->claim("fixture-hardware", "fixture-claim-code");
        device->recoverClaim("fixture-hardware", "fixture-claim-code");
        device->setTracking(false);
        device->revoke();
        device->finishPendingCleanup();
        device->prepareTransfer("00000000-0000-0000-0000-000000000001", {});
    }
    const auto pinStatus = pinStore.begin();
    kernel.switchUser("guest", true, "", 0);
    kernel.boot("guest", nullptr, 0);
#ifdef AMUSLATE_H2_MEMORY_DIAGNOSTICS
    amuslate::Checkpoint checkpoint;
    kernel.queueMultiplayerMove("guest", checkpoint, {}, 0, 0);
    kernel.applyServerAck("guest", {}, checkpoint);
    const std::array<uint8_t, amuslate::kH2PinSaltBytes> salt{};
    std::array<uint8_t, amuslate::kH2PinDigestBytes> digest{};
    pinStore.derivePin("000000", salt.data(), digest.data());
    protectedPin.enroll("00000000-0000-0000-0000-000000000001", "000000", session);
    protectedPin.verify("00000000-0000-0000-0000-000000000001", "000000");
#endif
    moveSync.sendNext("guest", "00000000-0000-0000-0000-000000000001");
    ownership.setTracking("guest", false);
    if (pinStatus == amuslate::Status::Ok) {
        protectedPin.verify("00000000-0000-0000-0000-000000000001", "000000");
    }
}

void loop() {}
