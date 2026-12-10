#pragma once

namespace AmuslatePairingConfig {
// Compile fixture only. The origin is reserved and the CA is deliberately invalid.
constexpr char PROJECT_ORIGIN[] = "https://amuslate-pairing-test.invalid";
constexpr char PUBLISHABLE_KEY[] = "sb_publishable_isolated_test";
constexpr char ROOT_CA_PEM[] = "compile-fixture";
constexpr char TIME_SERVER[] = "time-fixture.invalid";
}
