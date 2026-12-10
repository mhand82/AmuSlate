#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
build_dir="$(mktemp -d)"
trap 'rm -rf "$build_dir"' EXIT
config="$build_dir/platformio.ini"
cat platformio.ini > "$config"
cat >> "$config" <<'INI'

[env:amuslate_pairing_ci]
extends = env:amuslate_pairing_review
build_flags =
    ${env:amuslate_pairing_review.build_flags}
    -Itests/pairing_host/fixture
INI
pio run -c "$config" -e amuslate_pairing_ci
