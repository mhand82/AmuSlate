#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>

#include "amuslate/h2_console_startup.h"
#include "amuslate/h2_esp32_auth_transport.h"
#include "amuslate/h2_esp32_pin_store.h"
#include "amuslate/h2_littlefs_files.h"
#include "amuslate/h2_persistent_storage.h"

namespace {
using namespace amuslate;

H2LittleFsFiles files;
H2Esp32PinStore protectedStore;
H2PersistentStorage storage(files, &protectedStore);
// Development startup uses only offline guest access. A provisioned caller
// must construct the auth transport with its CA and install trusted time.
H2Esp32AuthTransport transport(nullptr);
H2SupabaseAuth auth(transport, {}, {});
H2PlayerSession session(storage, auth);
H2Kernel kernel(storage, session);
H2ConsoleStartup startup(kernel, session);
}

void setup() {
    Serial.begin(115200);
    const auto protectedStatus = protectedStore.begin();
    const auto boot = startup.startGuest();
    Serial.printf("AmuSlate guest startup: %u (protected storage: %u)\n",
                  static_cast<unsigned>(boot.code), static_cast<unsigned>(protectedStatus));
}

void loop() {
    delay(50);
}
#endif
