#!/usr/bin/env python3
"""Collect hardware performance counters for each kernel with `perf stat`.

Linux only. Needs the `perf` tool (package linux-tools-* / linux-perf) and
permission to read counters, e.g.:
    sudo sysctl kernel.perf_event_paranoid=1      # or run this script with sudo
Virtual machines and containers frequently expose no hardware counters; in that
case perf reports "<not supported>" and those events are recorded as empty.

Writes results/perf.csv in long format (kernel, n, opt, event, value, ...).
Counter values cover the whole process (including matrix initialisation, which
is O(n^2) and negligible next to the O(n^3) kernel).
"""
from __future__ import annotations

import argparse
import csv
import shutil
import subprocess
import sys
from pathlib import Path

from analysis.common import BUILD, RESULTS, require_binary, save_machine_info

DEFAULT_EVENTS = [
    "cycles", "instructions",
    "cache-references", "cache-misses",
    "L1-dcache-loads", "L1-dcache-load-misses",
    "LLC-loads", "LLC-load-misses",
    "branch-misses",
]
KERNELS = ["ijk", "ikj", "jki", "blocked", "ijk_bt"]


def parse_perf_output(text: str) -> list[dict]:
    """Parse the stderr of `perf stat -x,` into [{event, value, unit, percent}].

    Line format: value,unit,event,run_time,percent_running[,...]. Unsupported
    or uncounted events have a value such as "<not supported>" and are returned
    with value=None. A ":u"/":k" modifier suffix on the event name is removed.
    """
    out = []
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split(",")
        if len(parts) < 3:
            continue
        raw_value, unit, event = parts[0].strip(), parts[1].strip(), parts[2].strip()
        event = event.split(":")[0] if ":" in event and not event.startswith("<") else event
        try:
            value = float(raw_value)
        except ValueError:
            value = None
        percent = None
        if len(parts) > 4:
            try:
                percent = float(parts[4])
            except ValueError:
                pass
        out.append({"event": event, "value": value, "unit": unit, "percent": percent})
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--n", type=int, default=512)
    ap.add_argument("--reps", type=int, default=3)
    ap.add_argument("--opt", default="O2", help="which benchmark binary to profile (O0, O1, O2, O3, O3native)")
    ap.add_argument("--tile", type=int, default=32)
    ap.add_argument("--kernels", nargs="+", default=KERNELS)
    ap.add_argument("--events", nargs="+", default=DEFAULT_EVENTS)
    ap.add_argument("--out", type=Path, default=RESULTS / "perf.csv")
    ap.add_argument("--require", action="store_true", help="exit with an error if perf is unavailable")
    args = ap.parse_args()

    if not shutil.which("perf"):
        msg = "perf not found - skipping hardware counters (install linux-tools-generic on Ubuntu)."
        print(msg, file=sys.stderr)
        return 1 if args.require else 0

    binary = require_binary(BUILD / f"matmul_bench_{args.opt}")
    rows = []
    for kernel in args.kernels:
        cmd = ["perf", "stat", "-x,", "-e", ",".join(args.events), "--", str(binary),
               "--n", str(args.n), "--reps", str(args.reps), "--warmup", "0", "--tile", str(args.tile),
               "--kernels", kernel, "--no-verify", "--no-header"]
        print(f"perf stat: {kernel} (n={args.n}, {args.opt})", flush=True)
        proc = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        if proc.returncode != 0 and not proc.stderr.strip():
            print(f"  perf failed for {kernel}", file=sys.stderr)
            continue
        for rec in parse_perf_output(proc.stderr):
            rows.append({"kernel": kernel, "n": args.n, "opt": args.opt, "reps": args.reps, **rec})

    if not rows:
        print("no counter data collected", file=sys.stderr)
        return 1 if args.require else 0
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=["kernel", "n", "opt", "reps", "event", "value", "unit", "percent"], lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    save_machine_info()
    usable = sum(1 for r in rows if r["value"] is not None)
    print(f"wrote {len(rows)} rows ({usable} with counter values) -> {args.out}")
    if usable == 0:
        print("warning: no counters were available (typical in VMs/containers). Run on bare-metal Linux for real data.", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
