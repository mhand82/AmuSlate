#pragma once

#ifdef ARDUINO_ARCH_ESP32
#include "amuslate/h4_update_coordinator.h"

namespace amuslate {

#if defined(AMUSLATE_H4_VERIFIED_ROLLBACK) && AMUSLATE_H4_VERIFIED_ROLLBACK
inline constexpr bool kH4VerifiedRollback = true;
#else
inline constexpr bool kH4VerifiedRollback = false;
#endif

// Call before opening user storage for recovery or enabling networking.
// The optional application probe must not mutate user data.
Status settleH4Esp32Startup(H2DurableFiles& files, IH2Storage& storage,
                            core::ResourceCoordinator& resources, bool rollbackVerified,
                            bool (*applicationHealthy)(), H4TrialOutcome& outcome);

} // namespace amuslate
#endif
