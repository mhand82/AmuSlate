#!/usr/bin/env python3
import argparse
import hashlib
import os
import sys

def main() -> int:
    parser = argparse.ArgumentParser(description="Validated rollback bootloader provisioning helper (verification gate).")
    parser.add_argument("--image", required=True, help="Path to rollback bootloader binary")
    parser.add_argument("--expected-sha256", required=True, help="Expected hex SHA-256 digest")
    parser.add_argument("--expected-size", type=int, required=True, help="Expected exact byte size")
    parser.add_argument("--offset", default="0x1000", help="Target flash offset (ESP32 default 0x1000)")
    parser.add_argument("--authorize-provisioning", action="store_true", help="Explicit owner authorization flag")
    args = parser.parse_args()

    if not args.authorize_provisioning:
        print("ERROR: Missing --authorize-provisioning. Refusing bootloader flash.", file=sys.stderr)
        return 2
    if args.offset.lower() != "0x1000":
        print(f"ERROR: Unexpected ESP32 bootloader offset '{args.offset}' (expected 0x1000).", file=sys.stderr)
        return 2
    if not os.path.isfile(args.image):
        print(f"ERROR: Bootloader artifact not found: {args.image}", file=sys.stderr)
        return 2

    with open(args.image, "rb") as f:
        data = f.read()

    if len(data) != args.expected_size:
        print(f"ERROR: Size mismatch: got {len(data)}, expected {args.expected_size}.", file=sys.stderr)
        return 2

    actual_sha = hashlib.sha256(data).hexdigest().lower()
    if actual_sha != args.expected_sha256.strip().lower():
        print(f"ERROR: SHA-256 mismatch: got {actual_sha}, expected {args.expected_sha256}.", file=sys.stderr)
        return 2

    print("VERIFIED: Artifact size, SHA-256, offset, and authorization passed. Physical flash remains gated.")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
