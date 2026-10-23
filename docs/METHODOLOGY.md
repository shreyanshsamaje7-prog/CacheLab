# Methodology and limitations

CacheLab produces two kinds of evidence. They answer different questions and must be reported separately.

| | Simulated (`cachesim`) | Measured (`matmul_bench`, `perf stat`) |
|---|---|---|
| Question | "What would an *ideal, configurable* cache do with this access pattern?" | "How fast does this code actually run on *this* CPU?" |
| Deterministic? | Yes - identical on every machine | No - depends on CPU, compiler, OS, frequency scaling, noise |
| Can vary cache geometry? | Yes, freely | No - you get the hardware you have |
| Includes prefetching, multi-level caches, out-of-order execution, TLB? | No | Yes |

## What the simulator models

- One cache level, data accesses only; 64-bit addresses taken as-is (no virtual-to-physical translation, no TLB).
- Power-of-two geometry: `size`, `block`, and `ways` (1 = direct-mapped ... all lines = fully associative).
- Write-back, write-allocate. Dirty evictions are counted as write-backs; memory traffic is not timed.
- Replacement: true LRU, FIFO, or Random (fixed seed). Real CPUs usually implement pseudo-LRU or other approximations, so true-LRU results are an approximation of hardware behaviour.
- Hit/miss counts only. There is **no timing model** - no latencies, bandwidth or overlap - so the simulator cannot predict run time.

## The matmul trace

`generate_matmul_trace` emits, for every inner iteration `C[i][j] += A[i][k] * B[k][j]`: read `A[i][k]`, read `B[k][j]`, read `C[i][j]`, write `C[i][j]`, in the exact order of the chosen loop nest (row-major `double`, three contiguous page-aligned matrices).

This treats **every operand as a memory access**, as an unoptimised (`-O0`-style) build would. An optimising compiler keeps loop-invariant values (`sum` in `ijk`, `A[i][k]` in `ikj`) in registers, which removes many of the accesses the trace contains. Consequences:

- Absolute hit rates are inflated for the ordering that reloads values (the reloaded value is almost always a hit).
- *Relative* conclusions - which loop order has better spatial locality, where conflict misses come from, how tile size interacts with capacity - are robust, because they depend on the *distinct addresses and their order*, not on repeated register-able reloads.

## 3C miss classification

Compulsory = first-ever reference to a block. Capacity = would also miss in a fully-associative LRU cache of the same total size. Conflict = misses only because of limited associativity. This is the standard "shadow cache" definition. The shadow cache is always **LRU**, so the split is only a clean "mapping vs. capacity" story when the simulated cache also uses LRU. With FIFO or Random, a *fully associative* cache can still report "conflict" misses (measured on 8 KiB / `ijk` / n=64: 1,664 under FIFO, 17,435 under Random, 0 under LRU); read those as "misses the replacement policy caused that LRU would have avoided", not as a mapping effect.

## Benchmark procedure

- Five kernels, identical inputs, results verified against `ijk` (relative tolerance 1e-9; different summation orders and FMA contraction change the last bits).
- One warm-up run, then N timed runs with `std::chrono::steady_clock`; the **minimum** is used for headline numbers (least affected by interference), median and mean are also recorded.
- Binaries for `-O0`, `-O1`, `-O2`, `-O3`, and `-O3 -march=native` come from identical sources. `-march=native` binaries are not portable to other CPUs.
- Benchmarks run sequentially on purpose.

### Getting stable numbers

Close other applications; on Linux use the `performance` CPU governor (`sudo cpupower frequency-set -g performance`), pin to one core (`taskset -c 2 python3 -m analysis.run_bench`), and disable turbo only if you need run-to-run repeatability more than peak speed. Always publish `results/machine.json` with your numbers. Laptops thermally throttle: re-run if the first and last repetitions differ markedly.

## Hardware counters (`perf stat`)

`analysis/run_perf.py` runs each kernel under `perf stat` with: `cycles, instructions, cache-references, cache-misses, L1-dcache-loads, L1-dcache-load-misses, LLC-loads, LLC-load-misses, branch-misses`.

- Counter names and semantics are vendor/microarchitecture specific. Generic `cache-misses` usually means last-level-cache misses on Intel but its meaning varies; check `perf list` on your machine.
- Counts cover the whole process (matrix initialisation included - O(n^2), negligible against O(n^3)).
- If more events are requested than the CPU has counters, perf multiplexes and scales; the `percent` column shows how long each event was actually counted.
- Hardware counters are typically unavailable in VMs/containers - rows then have an empty `value`.

## Comparing simulation with measurement

A sound comparison is *qualitative and per-level*: e.g. "the simulator predicts `jki` has ~2x the miss rate of `ikj` on a cache with L1-like geometry; measured L1-dcache-load-misses/loads shows the same ordering." Expect numerical disagreement and explain it (prefetchers hide strided misses, the L2 absorbs L1 misses, register allocation removes accesses, true LRU vs pseudo-LRU). Agreement in *ordering* and disagreement in *magnitude*, with a reasoned explanation, is a strong result.

## Known simplifications worth stating in a write-up

1. No timing/AMAT model (could be added: `AMAT = hit_time + miss_rate * miss_penalty`).
2. Single level (add an L2 by chaining two `Cache` objects).
3. No prefetcher.
4. Random replacement is deterministic by design; results for Random are one sample, not an expectation.
