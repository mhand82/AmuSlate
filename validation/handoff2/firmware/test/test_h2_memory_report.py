import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "h2_memory_report.py"


class MemoryReportTest(unittest.TestCase):
    def run_report(self, logs, *args):
        with tempfile.TemporaryDirectory() as directory:
            paths = []
            for index, (content, encoding) in enumerate(logs):
                path = Path(directory) / f"capture-{index}.log"
                path.write_text(content, encoding=encoding)
                paths.append(str(path))
            return subprocess.run(
                [sys.executable, str(SCRIPT), *args, *paths],
                check=False,
                capture_output=True,
                text=True,
            )

    def test_nested_calls_and_independent_boots(self):
        first = (
            "12:00 H2MEM move_queue begin heap_free=200 heap_largest=180 heap_min=150 stack_min=90\n"
            "12:01 H2MEM checkpoint_save begin heap_free=160 heap_largest=145 heap_min=140 stack_min=85 elapsed_us=0\n"
            "12:02 H2MEM checkpoint_save end heap_free=165 heap_largest=142 heap_min=110 stack_min=70 elapsed_us=1200\n"
            "12:03 H2MEM move_queue end heap_free=190 heap_largest=170 heap_min=110 stack_min=70\n"
        )
        second = (
            "H2MEM boot_recovery begin heap_free=200 heap_largest=190 heap_min=188 stack_min=100\n"
            "H2MEM boot_recovery end heap_free=180 heap_largest=177 heap_min=160 stack_min=60\n"
            "H2BENCH_POWER_CYCLE_RECOVERY_PASS\n"
        )
        result = self.run_report([(first, "utf-8"), (second, "utf-16")], "--expect", "power-cycle")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("checkpoint_save: 1 complete", result.stdout)
        self.assertIn("heap_min=110 B, stack_min=70 B", result.stdout)
        self.assertIn("heap_min=160 B, stack_min=60 B", result.stdout)
        self.assertIn("max_elapsed_us=1200 (1 timed)", result.stdout)

    def test_incomplete_and_missing_pass(self):
        log = (
            "H2MEM move_queue begin heap_free=200 heap_largest=180 heap_min=150 stack_min=90\n"
            "H2MEM checkpoint_save end heap_free=165 heap_largest=142 heap_min=110 stack_min=70\n"
            "H2MEM malformed\n"
        )
        result = self.run_report([(log, "utf-8")], "--expect", "storage")
        self.assertEqual(result.returncode, 1)
        self.assertIn("unmatched move_queue begin", result.stdout)
        self.assertIn("unmatched checkpoint_save end", result.stdout)
        self.assertIn("malformed H2MEM record", result.stdout)
        self.assertIn("Expected completion marker missing", result.stdout)


if __name__ == "__main__":
    unittest.main()
