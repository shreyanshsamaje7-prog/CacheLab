#!/usr/bin/env python3
"""Run the real matrix-multiplication benchmark at every optimisation level.

Writes results/bench.csv and results/machine.json.

Experiments (column `experiment`):
  opt_levels  every kernel x every compiler optimisation level x matrix size
  tile_sweep  the blocked kernel at -O3 for several tile sizes (largest n)

Benchmarks run one at a time on purpose: running them in parallel would make
the cores fight over shared caches and memory bandwidth and ruin the timings.
For stable numbers, close other programs and (on Linux) consider
`sudo cpupower frequency-set -g performance` and `taskset -c 2 ...`.
"""
from __future__ import annotations

import argparse
import csv
import io
from pathlib import Path

from analysis.common import BUILD, RESULTS, require_binary, run_capture, save_machine_info

OPT_LEVELS = ["O0", "O1", "O2", "O3", "O3native"]


def run_bench(binary: Path, label: str, n: int, reps: int, tile: int, kernels: str | None = None) -> list[dict]:
    cmd = [str(binary), "--n", str(n), "--reps", str(reps), "--tile", str(tile), "--label", label]
    if kernels:
        cmd += ["--kernels", kernels]
    return list(csv.DictReader(io.StringIO(run_capture(cmd))))


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--sizes", type=int, nargs="+", default=[128, 256, 512], help="matrix sizes n")
    ap.add_argument("--reps", type=int, default=5, help="timed repetitions per kernel (min/median reported)")
    ap.add_argument("--tile", type=int, default=32, help="tile for the blocked kernel in opt_levels runs")
    ap.add_argument("--tiles", type=int, nargs="+", default=[4, 8, 16, 32, 64, 128], help="tile sizes for tile_sweep")
    ap.add_argument("--opt-levels", nargs="+", default=OPT_LEVELS)
    ap.add_argument("--quick", action="store_true", help="tiny run for smoke tests / CI")
    ap.add_argument("--out", type=Path, default=RESULTS / "bench.csv")
    args = ap.parse_args()

    if args.quick:
        args.sizes, args.reps, args.tiles, args.opt_levels = [64, 128], 2, [8, 32], ["O0", "O2", "O3"]

    rows: list[dict] = []
    for opt in args.opt_levels:
        binary = require_binary(BUILD / f"matmul_bench_{opt}")
        for n in args.sizes:
            print(f"[opt_levels] {opt:9s} n={n} ...", flush=True)
            for r in run_bench(binary, opt, n, args.reps, args.tile):
                r["experiment"] = "opt_levels"
                rows.append(r)

    sweep_opt = "O3" if "O3" in args.opt_levels else args.opt_levels[-1]
    binary = require_binary(BUILD / f"matmul_bench_{sweep_opt}")
    n = max(args.sizes)
    for t in args.tiles:
        if t > n:
            continue
        print(f"[tile_sweep] {sweep_opt} n={n} tile={t} ...", flush=True)
        for r in run_bench(binary, sweep_opt, n, args.reps, t, kernels="blocked"):
            r["experiment"] = "tile_sweep"
            rows.append(r)

    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0].keys()), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    info = save_machine_info()
    print(f"wrote {len(rows)} rows -> {args.out}\nmachine description -> {info}")


if __name__ == "__main__":
    main()
