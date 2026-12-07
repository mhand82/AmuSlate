#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>

#include "amuslate/h2_esp32_console.h"
#include "amuslate/h2_esp32_pin_store.h"
#include "amuslate/h2_littlefs_files.h"
#include "amuslate/h2_persistent_storage.h"

namespace {
using namespace amuslate;

H2LittleFsFiles files;
H2Esp32PinStore protectedStore;
H2PersistentStorage storage(files, &protectedStore);
// This development image starts offline with empty provisioning.
H2Esp32Console console(storage, nullptr, {}, {}, H2ReviewedRpcOptions{}, &protectedStore, &protectedStore);
}

void setup() {
    Serial.begin(115200);
    const auto protectedStatus = protectedStore.begin();
    const auto boot = console.startGuest();
    Serial.printf("AmuSlate guest startup: %u (protected storage: %u)\n",
                  static_cast<unsigned>(boot.code), static_cast<unsigned>(protectedStatus));
}

void loop() {
    delay(50);
}
#endif
