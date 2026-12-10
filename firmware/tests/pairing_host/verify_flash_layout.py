"""Verify the candidate layout against the Arduino ESP32 4 MiB defaults."""
import csv
import os
from pathlib import Path
import subprocess
import sys
import tempfile

FIRMWARE = Path(__file__).resolve().parents[2]
CORE = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))
TOOLS = CORE / "packages" / "framework-arduinoespressif32" / "tools"
SOURCE = FIRMWARE / "partitions" / "pairing-review.csv"


def partitions(path):
    with path.open() as file:
        rows = ([cell.strip() for cell in row] for row in csv.reader(
            line for line in file if line.strip() and not line.lstrip().startswith("#")
        ))
        return {name: (kind, subtype, int(offset, 0), int(size, 0), flags)
                for name, kind, subtype, offset, size, flags in rows}


base = partitions(TOOLS / "partitions" / "default.csv")
review = partitions(SOURCE)
for protected in ("nvs", "otadata", "app0", "app1", "spiffs"):
    assert review[protected] == base[protected], f"{protected} moved or changed size"

assert review["pairing_nvs"] == ("data", "nvs", 0x3FC000, 0x3000, "")
assert review["pairing_keys"] == ("data", "nvs_keys", 0x3FF000, 0x1000, "encrypted")
assert review["coredump"][:3] == base["coredump"][:3]
assert review["coredump"][2] + review["coredump"][3] == review["pairing_nvs"][2]
assert review["pairing_keys"][2] + review["pairing_keys"][3] == 4 * 1024 * 1024
with tempfile.TemporaryDirectory() as temporary:
    binary = Path(temporary) / "pairing.bin"
    subprocess.run([sys.executable, str(TOOLS / "gen_esp32part.py"), "--flash-size", "4MB",
                    str(SOURCE), str(binary)], check=True)
    assert binary.is_file()

print("PAIRING_FLASH_LAYOUT_PASSED: unchanged OTA/default NVS/LittleFS, encrypted pairing keys and 4 MiB bound")
