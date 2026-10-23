#!/usr/bin/env python3
"""Run the cache simulator over a grid of configurations and workloads.

Writes results/sim_sweep.csv. The simulator is deterministic, so these results
are exactly reproducible on any machine.

Experiments (column `experiment`):
  grid    cache size x associativity x loop order           (LRU)
  tile    blocked-multiplication tile size sweep
  policy  LRU vs FIFO vs Random on a fixed cache
"""
from __future__ import annotations

import argparse
import csv
import io
import os
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from analysis.common import BUILD, RESULTS, require_binary, run_capture

ORDERS = ["ijk", "ikj", "jki", "blocked"]


def build_jobs(n: int, quick: bool, tile: int) -> list[dict]:
    sizes = [4096, 16384, 65536] if quick else [2048, 4096, 8192, 16384, 32768, 65536]
    ways = [1, 4, 0] if quick else [1, 2, 4, 8, 0]
    jobs = []
    for size in sizes:
        for w in ways:
            for order in ORDERS:
                jobs.append(dict(experiment="grid", size=size, ways=w, order=order, tile=tile, policy="lru"))
    tiles = [4, 16, 64] if quick else [2, 4, 8, 16, 32, 64]
    for size in ([8192] if quick else [8192, 32768]):
        for t in tiles:
            jobs.append(dict(experiment="tile", size=size, ways=4, order="blocked", tile=t, policy="lru"))
    for policy in ["lru", "fifo", "random"]:
        for order in ORDERS:
            jobs.append(dict(experiment="policy", size=8192, ways=4, order=order, tile=tile, policy=policy))
    for j in jobs:
        j["n"] = n
    return jobs


def run_job(binary: Path, job: dict) -> dict:
    cmd = [str(binary), "--size", str(job["size"]), "--ways", str(job["ways"]), "--policy", job["policy"],
           "--gen", "matmul", "--n", str(job["n"]), "--order", job["order"], "--tile", str(job["tile"]),
           "--format", "csv", "--no-header"]
    header = ("size_bytes,block_bytes,ways,mapping,policy,workload,n,order,tile,accesses,reads,writes,hits,misses,"
              "hit_rate,compulsory,capacity,conflict,evictions,writebacks").split(",")
    row = next(csv.reader(io.StringIO(run_capture(cmd))))
    rec = dict(zip(header, row))
    rec["experiment"] = job["experiment"]
    rec["tile_param"] = job["tile"]  # the --tile value, even for non-blocked orders
    return rec


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--n", type=int, default=64, help="matrix dimension (default 64)")
    ap.add_argument("--tile", type=int, default=16, help="tile for the 'blocked' order in grid/policy runs")
    ap.add_argument("--quick", action="store_true", help="small grid for smoke tests / CI")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--binary", type=Path, default=BUILD / "cachesim")
    ap.add_argument("--out", type=Path, default=RESULTS / "sim_sweep.csv")
    args = ap.parse_args()

    binary = require_binary(args.binary)
    jobs = build_jobs(args.n, args.quick, args.tile)
    print(f"running {len(jobs)} simulations (n={args.n}) on {args.jobs} worker(s)...")
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        rows = list(pool.map(lambda j: run_job(binary, j), jobs))

    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0].keys()), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    print(f"wrote {len(rows)} rows -> {args.out}")


if __name__ == "__main__":
    main()
