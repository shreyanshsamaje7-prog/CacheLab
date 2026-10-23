# CacheLab - CPU Cache Simulator & Performance Analyzer

[![CI](https://github.com/YOUR_USERNAME/cachelab/actions/workflows/ci.yml/badge.svg)](https://github.com/YOUR_USERNAME/cachelab/actions/workflows/ci.yml)
![C++17](https://img.shields.io/badge/C%2B%2B-17-blue) ![Python](https://img.shields.io/badge/Python-3.11%2B-blue) ![License](https://img.shields.io/badge/license-MIT-green)

CacheLab investigates how **memory access patterns affect performance**. It has two halves that are deliberately kept separate:

1. **A configurable cache simulator (C++)** - direct-mapped, N-way set-associative and fully associative caches with LRU / FIFO / Random replacement, write-back + write-allocate, and 3C miss classification (compulsory / capacity / conflict).
2. **A real benchmark (C++) and analysis pipeline (Python)** - five matrix-multiplication kernels (loop reordering, tiling, transposition) built at `-O0` ... `-O3 -march=native`, timed on your machine, with an optional `perf stat` wrapper for hardware counters.

> **Simulated results are not measurements of a real CPU.** The simulator models one idealised cache level; real processors have multiple levels, prefetchers, out-of-order execution and more. Figures are labelled `SIMULATED` or `MEASURED` and the two are never mixed. See [docs/METHODOLOGY.md](docs/METHODOLOGY.md).

## Quick start

Requirements: Linux/macOS, `g++` (C++17), GNU `make`, Python 3.11+.

```bash
python3 -m venv .venv && source .venv/bin/activate
pip install -r requirements-dev.txt     # pinned versions

make all                                # simulator + benchmark binaries + unit tests
make check                              # C++ unit tests + Python integration tests
scripts/run_all.sh                      # build, test, simulate, benchmark, plot (~1-2 min)
```

Results land in `results/*.csv` and `results/figures/*.png`. Use `scripts/run_all.sh --quick` for a 10-second smoke run.

## Using the simulator

```console
$ ./build/cachesim --size 8192 --block 64 --ways 4 --gen matmul --n 64 --order ikj
CacheLab simulation
  cache     : 8192 B, 64 B lines, 128 lines, 32 sets
  mapping   : 4-way set-associative (4 ways), policy LRU
  workload  : matmul n=64 order=ikj

  accesses  : 1048576 (786432 reads, 262144 writes)
  hits      : 1014784
  misses    : 33792 (33792 read, 0 write)
  hit rate  : 96.7773 %
  miss types: compulsory 1536, capacity 32256, conflict 0
  evictions : 33664 (504 dirty write-backs)
```

Use your own address trace (`R 0x7ffe1000` / `W 0x7ffe1008`, `#` comments allowed - e.g. converted from Valgrind/Lackey or Pin output):

```bash
./build/cachesim --size 32768 --ways 8 --policy lru --trace my_program.trace --format json
```

Options: `--size --block --ways (1=direct, 0=fully assoc.) --policy lru|fifo|random --no-classify --format text|csv|json`. Run `./build/cachesim --help`.

## Running the real benchmark

```bash
./build/matmul_bench_O3 --n 512 --reps 5 --tile 32 --label O3
python3 -m analysis.run_bench                 # all kernels x all -O levels x n = 128/256/512
```

Every kernel's output is verified against the textbook `ijk` result before its time is reported.

### Hardware counters (Linux only, optional)

```bash
sudo apt install linux-tools-generic          # provides `perf`
sudo sysctl kernel.perf_event_paranoid=1      # allow counter access
python3 -m analysis.run_perf --opt O2 --n 512 # -> results/perf.csv
python3 -m analysis.plot_results              # adds results/figures/perf_counters.png
```

Virtual machines and containers often expose no hardware counters; the script then records those events as unavailable instead of failing. Collect these on bare-metal Linux.

## What the simulator shows (deterministic, reproducible anywhere)

All numbers: 64x64 `double` matrices, 64 B lines, LRU, memory-level trace (see methodology).

| 8 KiB cache | direct-mapped | 2-way | 4-way | 8-way | fully assoc. |
|---|---|---|---|---|---|
| `ijk` (textbook) | 67.3 % | 73.7 % | 74.5 % | 74.5 % | 96.8 % |
| `ikj` | 87.8 % | 95.7 % | 96.8 % | 96.8 % | 96.8 % |
| `jki` | 47.9 % | 49.6 % | 49.6 % | 49.6 % | 49.6 % |
| `blocked` (tile 16) | 90.2 % | 97.6 % | 98.1 % | 96.6 % | 99.5 % |

![hit rate vs size](docs/img/sim_hit_rate_vs_size.png)

Observations the data supports:

- **Loop order alone changes the hit rate from ~50 % to ~97 %.** `ikj` walks `B` and `C` along rows (unit stride) and uses every byte of each 64 B line; `jki` strides by a whole row and wastes most of each line.
- **`ijk` on a direct-mapped cache is dominated by conflict misses** (309,540 of 343,332 misses). A 64-element row of `double` is 512 B, so a walk down a column of `B` lands in only 16 of the 128 sets. Associativity helps but only partly: 4-way is still at 74.5 % and only a fully associative cache recovers 96.8 %, because even 4-way maps the column to just 4 sets. A bigger cache of the same mapping would not fix it either.
- **Tiling has a sweet spot.** With an 8 KiB cache the best tile is 8; tile 32-64 gives back the benefit because the tile working set no longer fits.
- **More associativity is not always better under LRU.** At 32 KiB, 2-way beats fully associative for `ijk` (98.4 % vs 96.8 %) - cyclic reuse bigger than the cache is LRU's worst case. Worth reproducing with `--ways` and `--policy` to see for yourself.

![associativity](docs/img/sim_associativity.png) ![miss types](docs/img/sim_miss_types.png)

## Your measured results

Benchmark numbers depend entirely on your CPU, compiler and OS, so none are committed here. After `scripts/run_all.sh`, paste your own table:

| Kernel (n = 512, -O3) | best time (ms) | GFLOP/s | speed-up vs `ijk` |
|---|---|---|---|
| ijk | _fill in_ | | 1.0x |
| ikj | | | |
| blocked (tile = ?) | | | |

Include `results/machine.json` (CPU model, cache sizes, compiler) alongside any numbers you publish. Honest note from development: on a CPU with a large L2, a well-ordered `ikj` loop is already close to blocked performance; blocking pays off more as `n` outgrows your caches. Report what *you* measure.

## Project layout

```
include/cachelab/   cache.hpp  trace.hpp  matmul.hpp      public headers
src/                cache.cpp  trace.cpp  matmul.cpp       library code
                    cachesim_main.cpp  bench_main.cpp      the two executables
tests/              test_cache.cpp (C++ unit)  test_integration.py (pytest end-to-end)
analysis/           run_sim_sweep.py  run_bench.py  run_perf.py  plot_results.py  common.py
scripts/run_all.sh  one-command pipeline
docs/               ARCHITECTURE.md  METHODOLOGY.md  INTERVIEW_NOTES.md  NEXT_STEPS.md
Makefile  CMakeLists.txt     two equivalent build systems
requirements.txt  requirements.lock   pinned / fully-resolved Python dependencies
```

Design overview: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Testing

- `make test` - 271 C++ checks: hand-calculated hit/miss scenarios (spatial/temporal locality, conflict vs capacity misses, LRU vs FIFO ordering, write-back accounting), config validation, trace parsing, and invariants (`hits + misses == accesses`, `compulsory + capacity + conflict == misses`) over every loop order and mapping.
- `make pytest` - CLI behaviour and error handling, benchmark kernel agreement, `perf` output parsing, and the sweep -> plot pipeline.
- CI runs all of the above plus a quick pipeline smoke test on every push.

## Limitations

Single cache level, data accesses only, no prefetcher, no TLB, no coherence, fixed 64-bit physical addresses taken as-is, and the matmul trace treats every operand as a memory access (no register allocation). Details and consequences in [docs/METHODOLOGY.md](docs/METHODOLOGY.md).

## License

MIT - see [LICENSE](LICENSE).
