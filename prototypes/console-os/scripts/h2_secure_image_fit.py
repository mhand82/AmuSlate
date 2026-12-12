"""Check complete ESP32 image files against the AmuSlate 4 MiB review layout."""

import argparse
import csv
from pathlib import Path


LAYOUT = Path(__file__).resolve().parents[1] / "partitions_amuslate_secure_review_4mb.csv"
BOOTLOADER_OFFSET = 0x1000
PARTITION_TABLE_OFFSET = 0x8000
ESP_IMAGE_MAGIC = b"\xe9"


def application_limit(layout):
    with layout.open(encoding="utf-8") as source:
        rows = csv.reader(line for line in source if line.strip() and not line.lstrip().startswith("#"))
        sizes = {row[3].strip(): int(row[4], 0) for row in rows if row[1].strip() == "app"}
    if len(sizes) != 2 or not all(sizes.values()):
        raise ValueError("expected two nonempty application slots")
    return min(sizes.values())


def check_image(path, limit):
    with path.open("rb") as source:
        if source.read(1) != ESP_IMAGE_MAGIC:
            raise ValueError(f"invalid ESP image header in {path}")
        source.seek(0, 2)
        size = source.tell()
    if size > limit:
        raise ValueError(f"{path} exceeds its flash region by {size - limit} bytes")
    return size


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bootloader", type=Path, required=True)
    parser.add_argument("--application", type=Path, required=True)
    parser.add_argument("--layout", type=Path, default=LAYOUT)
    parser.add_argument("--table-offset", type=lambda value: int(value, 0), default=PARTITION_TABLE_OFFSET)
    args = parser.parse_args()
    try:
        if not BOOTLOADER_OFFSET < args.table_offset < 4 * 1024 * 1024 or args.table_offset % 4096:
            raise ValueError("partition table offset must be a sector boundary within ESP32 flash")
        boot_limit = args.table_offset - BOOTLOADER_OFFSET
        app_limit = application_limit(args.layout)
        for label, path, limit in (
            ("bootloader", args.bootloader, boot_limit),
            ("application", args.application, app_limit),
        ):
            size = check_image(path, limit)
            print(f"{label}: {size} bytes, limit {limit}, remaining {limit - size}")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print("H2_SECURE_IMAGE_FIT_PASS (file size and header only)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
