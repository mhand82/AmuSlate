#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
build_dir="$(mktemp -d)"
trap 'rm -rf "$build_dir"' EXIT
c++ -std=c++17 -Wall -Wextra -Werror \
  -Itests/save_host/stubs -Itests/pairing_host/stubs -Isrc/core -I.pio/libdeps/amuslate_esp32/ArduinoJson/src \
  tests/save_host/save_manager_test.cpp src/core/save_manager.cpp -o "$build_dir/save_manager_test"
"$build_dir/save_manager_test"
