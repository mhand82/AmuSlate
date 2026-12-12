"""Summarize Handoff 2 ESP32 memory diagnostics from serial captures."""

import argparse
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
import re


CAPTURE = re.compile(
    r"\bH2MEM (\w+) (begin|end) heap_free=(\d+) heap_largest=(\d+) "
    r"heap_min=(\d+) stack_min=(\d+)(?: elapsed_us=(\d+))?$"
)
PASS_MARKERS = {
    "storage": "H2BENCH_LITTLEFS_WORKLOAD_PASS",
    "ack-interruption": "H2BENCH_ACK_INTERRUPTION_PASS",
    "power-cycle": "H2BENCH_POWER_CYCLE_RECOVERY_PASS",
    "checkpoint-tear": "H2BENCH_CHECKPOINT_TEAR_RECOVERY_PASS",
    "tls": "H2TLS_BENCH_PASS",
    "pin": "H2BENCH_PIN_WORKLOAD_PASS",
}


@dataclass
class Capture:
    samples: dict
    markers: set
    problems: list


def parse_capture(text):
    active = []
    capture = Capture(defaultdict(list), set(), [])
    for number, line in enumerate(text.splitlines(), 1):
        capture.markers.update(marker for marker in PASS_MARKERS.values() if marker in line.split())
        entry = CAPTURE.search(line.rstrip())
        if entry is None:
            if re.search(r"\bH2MEM\b", line):
                capture.problems.append(f"line {number}: malformed H2MEM record")
            continue
        operation, phase, *values, elapsed = entry.groups()
        sample = tuple(map(int, values))
        if phase == "begin":
            active.append((operation, sample, number))
        elif not active or active[-1][0] != operation:
            capture.problems.append(f"line {number}: unmatched {operation} end")
        else:
            _, start, _ = active.pop()
            capture.samples[operation].append((start, sample, None if elapsed is None else int(elapsed)))
    for operation, _, number in active:
        capture.problems.append(f"line {number}: unmatched {operation} begin")
    if not capture.samples:
        capture.problems.append("no complete memory samples")
    return capture


def read_capture(path):
    data = path.read_bytes()
    encoding = "utf-16" if data.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig"
    return data.decode(encoding, errors="replace")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path, nargs="+")
    parser.add_argument("--expect", choices=PASS_MARKERS, help="Require this bench completion marker")
    args = parser.parse_args()
    failed = False
    found_expected = False
    for path in args.logs:
        try:
            capture = parse_capture(read_capture(path))
        except OSError as error:
            print(f"{path}: {error.strerror}")
            failed = True
            continue
        print(path)
        for operation, pairs in sorted(capture.samples.items()):
            minima = tuple(min(sample[i] for start, end, _ in pairs for sample in (start, end))
                           for i in range(4))
            durations = [elapsed for _, _, elapsed in pairs if elapsed is not None]
            timing = f", max_elapsed_us={max(durations)} ({len(durations)} timed)" if durations else ""
            print(
                f"  {operation}: {len(pairs)} complete, "
                f"sample_min_free={minima[0]} B, sample_min_largest={minima[1]} B, "
                f"heap_min={minima[2]} B, stack_min={minima[3]} B{timing}"
            )
        for marker in sorted(capture.markers):
            print(f"  {marker}")
        for problem in capture.problems:
            print(f"  incomplete: {problem}")
        failed |= bool(capture.problems)
        found_expected |= bool(args.expect and PASS_MARKERS[args.expect] in capture.markers)
    if args.expect and not found_expected:
        print(f"Expected completion marker missing for {args.expect}")
        failed = True
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
