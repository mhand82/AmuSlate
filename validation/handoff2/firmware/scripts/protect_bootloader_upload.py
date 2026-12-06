#!/usr/bin/env python3
import sys

# Fail-closed PlatformIO upload guard for Amuslate OS.
# Aborts immediately if an unsafe flash operation or forbidden argument is detected.

FORBIDDEN_FLAGS = {"--erase-all", "erase_flash"}

def main(argv: list[str]) -> int:
    if len(argv) < 2:
        print("ERROR: protect_bootloader_upload requires explicit mode and target arguments.", file=sys.stderr)
        return 2

    mode = argv[1]
    allowed_modes = {"app_only", "provisioning", "partition_migration", "ota_stage"}
    if mode not in allowed_modes:
        print(f"ERROR: Unsupported upload mode '{mode}'. Aborting fail-closed.", file=sys.stderr)
        return 2

    for arg in argv[2:]:
        if arg in FORBIDDEN_FLAGS:
            print(f"ERROR: Forbidden flash flag '{arg}' blocked fail-closed.", file=sys.stderr)
            return 2

    if mode == "app_only":
        for arg in argv[2:]:
            if any(token in arg for token in ("bootloader", "partition", "otadata", "nvs", "littlefs")):
                print(f"ERROR: app_only mode attempted to touch protected image '{arg}'. Aborting.", file=sys.stderr)
                return 2

    print(f"OK: Upload protection verified for mode={mode}")
    return 0

if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
