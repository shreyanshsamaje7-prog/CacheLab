# Interview notes for CacheLab

## 30-second pitch

"I built a cache simulator in C++ that supports direct-mapped, set-associative and fully-associative caches with LRU, FIFO and random replacement, and classifies misses as compulsory, capacity or conflict. I paired it with a real matrix-multiplication benchmark - five loop-order and tiling variants compiled at -O0 through -O3 - and a Python pipeline that plots both. The key discipline was keeping simulated results and real measurements separate and explaining where and why they differ."

## Resume entry (fill in YOUR measured numbers before using)

**CacheLab - CPU Cache Simulator & Performance Analyzer** | C++17 - Python - Linux - perf
- Built a configurable cache simulator (direct-mapped / N-way / fully associative; LRU, FIFO, random; write-back) with 3C miss classification, validated by 271 hand-calculated unit checks and CI.
- Benchmarked five matrix-multiplication kernels across five compiler optimisation levels; loop reordering changed measured runtime by **<X>x** on **<your CPU>** and simulation attributed the difference to **<finding>**.
- Automated a Python/Matplotlib pipeline and `perf stat` wrapper to compare simulated hit rates with hardware L1 miss counters, documenting where the model and hardware diverge.

Replace the `<...>` fields with real numbers from *your* run. Do not publish numbers you did not measure.

## Concepts you must be able to explain without notes

- Address -> tag / index / offset; why block and set counts are powers of two.
- Direct-mapped vs N-way vs fully associative: conflict misses vs hardware cost (parallel tag compares, replacement state).
- Spatial vs temporal locality, with an example of each from your own results.
- The 3 C's, and why conflict misses are defined against a fully-associative LRU cache.
- Write-back vs write-through; write-allocate vs no-write-allocate.
- Why true LRU is expensive in hardware (state grows as log2(ways!) bits per set) and what pseudo-LRU does.
- Why `-O2/-O3` changes results (register allocation, vectorisation, unrolling) and why `-O0` timings mostly measure instruction overhead.

## Likely questions - and where your project answers them

| Question | Where to look |
|---|---|
| Why is `ikj` faster than `ijk`? | Unit-stride inner loop on `B` and `C`; `sim_hit_rate_vs_size.png`, `bench_opt_levels.png` |
| Why does `ijk` have so many conflict misses when direct-mapped? | 512 B row stride maps a column of `B` to 16 of 128 sets (README) |
| Did blocking help on your machine? How did you pick the tile? | `bench_tile_sweep.png`, `sim_tile_sweep.png` - be ready for "less than expected" and explain large L2/prefetching |
| Why might higher associativity hurt with LRU? | 32 KiB `ijk`: 2-way 98.4 % vs fully associative 96.8 % (cyclic reuse; reproduce it, then explain it in your own words) |
| Why don't simulated and measured results match? | docs/METHODOLOGY.md - prefetcher, multi-level, register allocation, pseudo-LRU, no timing model |
| How do you know the simulator is correct? | Hand-calculated scenarios in `tests/test_cache.cpp`; invariants over all loop orders; I mutation-tested it (breaking LRU makes tests fail) |
| How would you add an L2? What about a prefetcher? | docs/ARCHITECTURE.md "Extending" |
| How would you make the benchmark more trustworthy? | Pinning, governor, many reps with min/median, verified output, `machine.json` |

## Be honest about

- It is a *model*. Say what it omits before you are asked.
- Which numbers are yours. If a graph came from the default sweep, say so.
- What you would do next (see docs/NEXT_STEPS.md roadmap).
