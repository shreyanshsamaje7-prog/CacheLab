# CacheLab - CPU Cache Simulator & Performance Analyzer

[![CI](https://github.com/shreyansh/cachelab/actions/workflows/ci.yml/badge.svg)](https://github.com/shreyansh/cachelab/actions/workflows/ci.yml)
![C++17](https://img.shields.io/badge/C%2B%2B-17-blue) ![Python](https://img.shields.io/badge/Python-3.11%2B-blue) ![License](https://img.shields.io/badge/license-MIT-green)

CacheLab investigates how **memory access patterns, cache hierarchy, and spatial/temporal locality govern CPU performance**. The project combines two halves:

1. **A configurable multi-level cache simulator (C++)**:
   - Direct-mapped, N-way set-associative, and fully associative caches.
   - Replacement policies: **LRU**, **FIFO**, and deterministic **Random**.
   - Write-back + write-allocate policy with dirty line eviction tracking.
   - 3C miss classification (**Compulsory**, **Capacity**, **Conflict**) via an $O(1)$ shadow LRU cache.
   - **Two-level cache hierarchy (L1 + L2)** with a non-inclusive / non-exclusive (NINE) inclusion policy.
   - **Average Memory Access Time (AMAT)** performance modeling with configurable cycle latencies.
   - CLI with Text, CSV, and JSON output formats.
2. **A real matrix multiplication benchmark (C++) and analysis pipeline (Python)**:
   - Five kernel variants: `ijk` (textbook), `ikj` (unit stride), `jki` (stride-N), `blocked` (tiled), and `ijk_bt` (transposed B).
   - Built at `-O0`, `-O1`, `-O2`, `-O3`, and `-O3 -march=native` with element-wise correctness verification.
   - Automated sweep, benchmarking, and Matplotlib visualization pipeline.

> **Methodology rule**: Simulated metrics and physical hardware measurements are strictly separated. The simulator models an ideal memory hierarchy; real CPUs feature hardware stride prefetchers, out-of-order execution, register allocation, and execution pipelines.

---

## Architecture

```mermaid
graph TD
    subgraph Workload & Traces
        T[Trace File R/W addr] --> SINK[AccessSink Callback]
        M[Synthetic Matmul Generator ijk, ikj, jki, blocked] --> SINK
    end

    subgraph Cache Simulator C++
        SINK --> L1[L1 Data Cache<br/>LRU / FIFO / Random<br/>Write-Back + Write-Allocate<br/>3C Miss Classification]
        L1 -- L1 Miss (Fetch) --> L2[L2 Unified Cache<br/>NINE Inclusion Policy]
        L1 -- L1 Dirty Eviction --> L2
        L2 -- L2 Miss / Dirty Eviction --> MEM[Main Memory DRAM]
        L1 & L2 & MEM --> STATS[Hierarchy Stats & AMAT Calculator]
        STATS --> CLI[cachesim CLI<br/>Text / CSV / JSON]
    end

    subgraph Real Benchmark Harness C++
        KERNELS[Matmul Kernels<br/>ijk, ikj, jki, blocked, ijk_bt] --> BENCH[bench_main.cpp<br/>Warm-up, N Repetitions,<br/>Numerical Verification]
        BENCH --> BINS[matmul_bench_O0 ... O3native]
    end

    subgraph Analysis & Visualization Python
        CLI --> SWEEP[analysis.run_sim_sweep]
        BINS --> RUNBENCH[analysis.run_bench]
        SWEEP --> SIMCSV[(results/sim_sweep.csv)]
        RUNBENCH --> BENCHCSV[(results/bench.csv)]
        BENCHCSV --> PLOT[analysis.plot_results]
        SIMCSV --> PLOT
        PLOT --> FIGS[results/figures/*.png]
    end
```

---

## Cache Hierarchy & AMAT Model

### 1. Two-Level Hierarchy (L1 + L2)
- **Routing**: All memory operations query L1 first. On an L1 hit, the request completes in L1 hit time ($t_{\text{L1}}$). On an L1 miss, dirty evictions from L1 are written back to L2, and the requested block is fetched from L2. If L2 misses, the block is fetched from main memory DRAM (`memory_reads++`). Dirty lines evicted from L2 are written back to DRAM (`memory_writes++`).
- **Inclusion Policy**: **Non-inclusive / Non-exclusive (NINE)**. Blocks in L1 may or may not be in L2. Clean L1 evictions do not invalidate L2, and L2 evictions do not back-invalidate L1. This avoids invalidation thrashing and accurately models modern x86 microarchitectures (such as AMD Zen).

### 2. Average Memory Access Time (AMAT)
AMAT provides the expected latency per memory reference in clock cycles:
$$\text{AMAT} = t_{\text{L1}} + m_{\text{L1}} \times (t_{\text{L2}} + m_{\text{L2\_local}} \times t_{\text{mem}})$$
- $t_{\text{L1}}$: L1 hit latency (default: 4.0 cycles).
- $m_{\text{L1}}$: L1 miss rate ($\text{L1 misses} / \text{L1 accesses}$).
- $t_{\text{L2}}$: L2 hit latency (default: 14.0 cycles).
- $m_{\text{L2\_local}}$: L2 local miss rate ($\text{L2 misses} / \text{L2 accesses}$).
- $t_{\text{mem}}$: Main memory access penalty (default: 150.0 cycles).

---

## Quick Start

### Prerequisites
- C++17 compiler (`g++` 7+, `clang++` 5+, or MSVC)
- GNU `make` or `cmake` (3.16+)
- Python 3.10+

### Build & Test

```bash
# Set up Python virtual environment
python3 -m venv .venv
source .venv/bin/activate       # On Windows: .venv\Scripts\Activate.ps1
pip install -r requirements-dev.txt

# Option A: GNU Make
make all                        # Compiles simulator, benchmarks (O0-O3native), and unit tests
make test                       # Runs 312 C++ unit tests
make pytest                     # Runs 17 Python integration tests
make check                      # Runs all tests

# Option B: CMake
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

---

## Usage Examples

### 1. Single-Level Simulation
```bash
./build/cachesim --size 8192 --block 64 --ways 4 --policy lru --gen matmul --n 64 --order ikj
```

### 2. Two-Level Hierarchy & AMAT Simulation
```bash
./build/cachesim --size 32768 --ways 8 --l2-size 262144 --l2-ways 8 \
                 --l1-hit 4 --l2-hit 14 --mem-penalty 150 \
                 --gen matmul --n 64 --order ikj
```

Output:
```console
CacheLab two-level hierarchy simulation
  L1 cache  : 32768 B, 64 B lines, 512 lines, 64 sets, 8-way set-associative, policy LRU
  L2 cache  : 262144 B, 64 B lines, 4096 lines, 512 sets, 8-way set-associative, policy LRU
  hierarchy : Non-inclusive / Non-exclusive (NINE), write-back + write-allocate
  latencies : L1 hit 4 cyc, L2 hit 14 cyc, memory penalty 150 cyc
  workload  : matmul n=64 order=ikj

[L1 Data Cache]
  accesses  : 1048576 (786432 reads, 262144 writes)
  hits      : 1014784
  misses    : 33792 (33792 read, 0 write)
  hit rate  : 96.7773 %
  miss rate : 3.2227 %
  miss types: compulsory 1536, capacity 32256, conflict 0
  evictions : 33280 (504 dirty write-backs to L2)

[L2 Unified Cache]
  accesses  : 34296 (33792 reads, 504 write-backs)
  hits      : 32760
  misses    : 1536
  local hit rate  : 95.5213 %
  local miss rate : 4.4787 %
  global miss rate: 0.1465 %
  evictions : 0 (0 dirty write-backs to DRAM)

[Main Memory (DRAM)]
  transfers : 1536 (1536 reads/fills, 0 writes/writebacks)

[Performance Metric]
  AMAT      : 4.6675 cycles
  formula   : AMAT = L1_hit + L1_miss_rate * (L2_hit + L2_miss_rate * mem_penalty)
```

### 3. Trace File Input
```bash
./build/cachesim --size 32768 --ways 8 --l2-size 262144 --trace trace.txt --format json
```

---

## Real Benchmark Measurements

The benchmark was executed directly on the host hardware using `python -m analysis.run_bench`:

### Machine Specifications (`results/machine.json`)
- **CPU**: 13th Gen Intel(R) Core(TM) i5-13420H (8 physical cores, 12 logical CPUs)
- **Compiler**: g++ (C++17) with `-O3` and `-O3 -march=native`
- **Host OS**: Windows 11 (AMD64)
- **Validation**: Every kernel output verified element-wise against `ijk` before timing.

### Kernel Performance ($N = 512$, `-O3`, 5 repetitions)

| Kernel | Description | Best Time (ms) | Median Time (ms) | GFLOP/s | Speedup vs `ijk` | Verification |
|---|---|:---:|:---:|:---:|:---:|:---:|
| `ijk` | Textbook 3-loop nested order | 397.2 ms | 413.9 ms | 0.68 | 1.00x | PASS |
| `ikj` | Unit-stride row-major access | 62.5 ms | 70.5 ms | 4.30 | **6.36x** | PASS |
| `jki` | Stride-N column traversal | 884.7 ms | 927.3 ms | 0.30 | **0.45x** | PASS |
| `blocked` | Tiled block computation (tile=32) | 83.1 ms | 88.9 ms | 3.23 | **4.78x** | PASS |
| `ijk_bt` | Explicitly transposed B matrix | 104.9 ms | 120.8 ms | 2.56 | **3.79x** | PASS |

### Optimization Level Comparison (`ikj` Kernel, $N = 512$)

| Optimization Level | Best Time (ms) | Throughput (GFLOP/s) | Relative Speedup |
|---|:---:|:---:|:---:|
| `-O0` | 335.0 ms | 0.80 GFLOP/s | 1.00x |
| `-O2` | 62.8 ms | 4.27 GFLOP/s | 5.33x |
| `-O3` | 62.5 ms | 4.30 GFLOP/s | 5.36x |
| `-O3 -march=native` | **32.0 ms** | **8.38 GFLOP/s** | **10.47x** |

### Tiling Parameter Sweep (`blocked` Kernel, $N = 512$, `-O3`)

| Tile Size | Best Time (ms) | Throughput (GFLOP/s) | Notes |
|:---:|:---:|:---:|---|
| $T = 4$ | 81.0 ms | 3.32 GFLOP/s | High loop overhead |
| $T = 8$ | 82.0 ms | 3.28 GFLOP/s | |
| $T = 16$ | 73.9 ms | 3.63 GFLOP/s | Working set fits in cache |
| $T = 32$ | 62.3 ms | 4.31 GFLOP/s | Good cache utilization |
| **$T = 64$** | **58.9 ms** | **4.56 GFLOP/s** | **Optimal tile sweet spot** |
| $T = 128$ | 78.3 ms | 3.43 GFLOP/s | Tile working set exceeds L1 cache |

![Optimization Levels](docs/img/bench_opt_levels.png)
![Tile Sweep](docs/img/bench_tile_sweep.png)

---

## Testing & Continuous Integration

- **312 C++ Unit Tests** (`tests/test_cache.cpp`): Hand-calculated spatial/temporal locality checks, set associativity mappings, LRU/FIFO/Random replacement, 3C classifications, L1 hit, L1 miss / L2 hit, L1 and L2 miss, dirty writeback cascades, AMAT hand calculations, and config validation.
- **17 Python Integration Tests** (`tests/test_integration.py`): Validates CLI formats (Text, CSV, JSON), CLI error exits, benchmark kernel correctness, and the automated plotting pipeline.
- **Dual Build Support**: Both `make` and `cmake` verified with zero warnings under `-Wall -Wextra -Wpedantic`.
- **Sanitizers**: AddressSanitizer and UndefinedBehaviorSanitizer enabled in CI.
- **GitHub Actions**: Automated build and test on push and pull requests ([.github/workflows/ci.yml](.github/workflows/ci.yml)).

---

## Limitations

- **Memory accesses modeled**: The simulator processes data accesses; instruction cache simulation and TLB address translation are not currently modeled.
- **Single-core**: Multi-core cache coherence protocols (e.g. MESI/MOESI) and interconnect contention are omitted.
- **Hardware vs Model**: Hardware counters (`perf stat`) are supported on Linux systems; environments without counter access record events as unavailable.

---

## License

MIT - see [LICENSE](LICENSE).
