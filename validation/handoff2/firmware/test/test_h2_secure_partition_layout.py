import csv
from pathlib import Path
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


if __name__ == "__main__":
    unittest.main()
