import csv
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


FIRMWARE = Path(__file__).resolve().parents[1]


def partitions(name):
    with (FIRMWARE / name).open(encoding="utf-8") as source:
        rows = csv.reader(line for line in source if line.strip() and not line.lstrip().startswith("#"))
        return [tuple(field.strip() for field in row) for row in rows]


class SecureLayoutTest(unittest.TestCase):
    def test_preserved_partitions_and_vault_geometry(self):
        stock = partitions("partitions_amuslate_4mb.csv")
        secure = partitions("partitions_amuslate_secure_review_4mb.csv")
        self.assertEqual(secure[:5], stock[:5])
        self.assertEqual(stock[5][0], "coredump")
        self.assertEqual(
            secure[5:],
            [
                ("nvs_keys", "data", "nvs_keys", "0x3F0000", "0x1000", "encrypted"),
                ("amuslate_keys", "data", "nvs_keys", "0x3F1000", "0x1000", "encrypted"),
                ("amuslate_sec", "data", "nvs", "0x3F2000", "0xE000", ""),
            ],
        )
        end = 0x9000
        for _, kind, _, offset, length, _ in secure:
            start, size = int(offset, 16), int(length, 16)
            self.assertEqual(start % (0x10000 if kind == "app" else 0x1000), 0)
            self.assertEqual(size % 0x1000, 0)
            self.assertGreaterEqual(start, end)
            end = start + size
        self.assertEqual(end, 4 * 1024 * 1024)

    def test_stock_platformio_remains_selected(self):
        ini = (FIRMWARE / "platformio.ini").read_text(encoding="utf-8")
        self.assertIn("board_build.partitions = partitions_amuslate_4mb.csv", ini)
        self.assertNotIn("partitions_amuslate_secure_review_4mb.csv", ini)
        self.assertNotIn("partitions_amuslate_secure_rev3_review_4mb.csv", ini)

    def test_rev3_review_fits_larger_bootloader_without_moving_ota_or_littlefs(self):
        stock = partitions("partitions_amuslate_4mb.csv")
        layout = partitions("partitions_amuslate_secure_rev3_review_4mb.csv")
        self.assertEqual(layout[:4], stock[1:5])
        self.assertEqual(layout[4], ("nvs", "data", "nvs", "0x3F0000", "0x5000", ""))
        end = 0xD000
        for _, kind, _, offset, length, _ in layout:
            start, size = int(offset, 16), int(length, 16)
            self.assertEqual(start % (0x10000 if kind == "app" else 0x1000), 0)
            self.assertEqual(size % 0x1000, 0)
            self.assertGreaterEqual(start, end)
            end = start + size
        self.assertEqual(end, 4 * 1024 * 1024)

    def test_image_boundaries_and_bad_header(self):
        with tempfile.TemporaryDirectory() as directory:
            boot = Path(directory) / "boot.bin"
            app = Path(directory) / "app.bin"
            cmd = [sys.executable, str(FIRMWARE / "scripts" / "h2_secure_image_fit.py"),
                   "--bootloader", str(boot), "--application", str(app)]
            boot.write_bytes(b"\xe9" + bytes(0x7000 - 1))
            app.write_bytes(b"\xe9" + bytes(0x170000 - 1))
            result = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("H2_SECURE_IMAGE_FIT_PASS", result.stdout)
            app.write_bytes(b"\xe9" + bytes(0x170000))
            result = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(result.returncode, 1)
            self.assertIn("by 1 bytes", result.stderr)
            boot.write_bytes(b"\x00" * 32)
            result = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(result.returncode, 1)
            self.assertIn("invalid ESP image header", result.stderr)


if __name__ == "__main__":
    unittest.main()
