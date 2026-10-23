# Architecture

```
                 +--------------------------+        +---------------------------+
 address trace   |  trace.cpp               |        |  matmul.cpp (real kernels)|
 file (R/W addr) |  - parse_trace_line      |        |  ijk ikj jki blocked ijk_bt|
        |        |  - read_trace_file       |        +-------------+-------------+
        v        |  - generate_matmul_trace |                      |
  +-----+----+-+--+-----------+--------------+                      v
  |  workload  |   AccessSink(addr, is_write)              +--------+---------+
  +-----+------+                                           | bench_main.cpp   |
        v                                                   |  warm-up, N reps,|
  +-----+--------------------+                              |  verify vs ijk   |
  | cache.cpp  (Cache)       |                              +--------+---------+
  | sets x ways, LRU/FIFO/   |                                       |
  | Random, write-back,      |   CSV / JSON / text                   | CSV
  | 3C shadow classification |------------+                          |
  +--------------------------+            v                          v
                                  +-------+--------+        +--------+---------+
                                  | cachesim CLI   |        | matmul_bench_O0..|
                                  +-------+--------+        | O3, O3native     |
                                          |                 +--------+---------+
            analysis/run_sim_sweep.py <---+                          |
                    |                       analysis/run_bench.py <--+
                    v                       analysis/run_perf.py  <-- perf stat (Linux)
             results/sim_sweep.csv          results/bench.csv, perf.csv, machine.json
                    \_______________________________/
                                    v
                      analysis/plot_results.py  ->  results/figures/*.png
```

## Components

**`cachelab::Cache`** (`cache.hpp/.cpp`). A cache is `sets x ways` lines stored set-major in one vector. An address is split into `offset | index | tag` using the power-of-two geometry:
`block = addr >> log2(block_bytes)`, `set = block & (sets-1)`, `tag = block >> log2(sets)`. Direct-mapped is `ways = 1`; fully associative is one set holding every line (`ways = 0` on the CLI). Replacement keeps per-line `last_used` (LRU) and `inserted` (FIFO) timestamps; invalid ways are always filled first. Random uses a fixed-seed `mt19937_64`, so runs are reproducible. Writes are write-back/write-allocate: a write miss fills the line and marks it dirty, and evicting a dirty line counts one write-back.

**3C classification.** For every access the cache also updates a *shadow* fully-associative LRU table of identical capacity (`LruTable`, O(1) via list + hash map) and a set of blocks ever seen. On a real miss: first-ever touch -> **compulsory**; else if the shadow cache would also have missed -> **capacity**; else (the fully-associative cache would have hit) -> **conflict**. Consequence: a fully-associative LRU cache has zero conflict misses by construction, which the tests assert.

**`trace.cpp`**. Everything that produces memory accesses goes through one callback type (`AccessSink`), so the simulator never needs to know whether accesses came from a file or a generator, and nothing is stored in memory.

**Benchmark.** Optimisation level is a property of how a binary is compiled, so the Makefile/CMake build five binaries (`-O0 -O1 -O2 -O3`, and `-O3 -march=native`) from the same sources. `bench_main` reports min / median / mean over N repetitions after warm-up and refuses to report a kernel whose result differs from `ijk`.

**Analysis.** Plain scripts with CSV as the interface between stages, so any stage can be re-run, replaced or inspected independently. `analysis/common.py` records `machine.json` (CPU model, cache sizes, compiler) next to every benchmark run.

## Extending

- **Second cache level:** wrap two `Cache` objects; on an L1 miss, call `l2.access(addr, is_write)`. Add L1 write-back traffic as L2 writes.
- **New replacement policy** (e.g. tree-PLRU, SRRIP): add an enum value and a case in `Cache::choose_victim`; add a hand-computed test.
- **New workload:** add a generator next to `generate_matmul_trace` that emits through `AccessSink` (stencil, linked-list walk, FFT butterfly).
- **New kernel:** append to the table in `matmul.cpp`; the benchmark, verification and plots pick it up automatically (add a colour in `plot_results.py` if you like).
