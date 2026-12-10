#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
build_dir="$(mktemp -d)"
trap 'rm -rf "$build_dir"' EXIT
c++ -std=c++17 -Wall -Wextra -Werror \
  -Itests/pairing_host/stubs -Isrc/network -Isrc/setup -I.pio/libdeps/amuslate_esp32/ArduinoJson/src \
  tests/pairing_host/device_pairing_client_test.cpp src/network/device_pairing_client.cpp src/setup/provisioning_input.cpp \
  -o "$build_dir/device_pairing_test"
"$build_dir/device_pairing_test"
