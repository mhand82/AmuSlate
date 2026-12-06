#include "amuslate/h2_esp32_auth_transport.h"
#include "amuslate/h2_littlefs_files.h"
#include "amuslate/h2_persistent_storage.h"

// CI-only entry point. It deliberately has no credentials, trust anchor, or
// network setup. This image is a compiler/linker probe, not console firmware.
namespace {
amuslate::H2LittleFsFiles files;
amuslate::H2PersistentStorage storage(files);
amuslate::H2Esp32AuthTransport transport(nullptr);
amuslate::H2SupabaseAuth auth(transport, {}, {});
amuslate::H2PlayerSession session(storage, auth);
amuslate::H2Kernel kernel(storage, session);
}

void setup() {
    kernel.boot("guest", nullptr, 0);
}

void loop() {}
