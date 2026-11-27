# Changelog

## v0.2.0 - Two-Level Cache Hierarchy & AMAT Model

- **Two-Level Cache Hierarchy (`CacheHierarchy`)**:
  - Independently configurable L1 and L2 caches (capacities, line sizes, associativities, replacement policies).
  - Clean non-inclusive / non-exclusive (NINE) inclusion policy with write-back + write-allocate.
  - Multi-level traffic routing: L1 hits serve in zero L2 time; L1 misses query L2; L1 dirty evictions write back to L2; DRAM transfers on L2 misses and L2 dirty writebacks.
- **Average Memory Access Time (AMAT)**:
  - Formulated and verified with configurable cycle access latencies:
    $\text{AMAT} = t_{\text{L1}} + m_{\text{L1}} \times (t_{\text{L2}} + m_{\text{L2\_local}} \times t_{\text{mem}})$.
- **Expanded Test Suite**:
  - Added 41 unit checks to `tests/test_cache.cpp` (312 checks total) covering L1 hits, L1 miss / L2 hits, double misses, dirty write-back cascades, and hand-calculated AMAT tests.
  - Added Python integration tests in `tests/test_integration.py` for two-level JSON and CSV output (17 tests total).
- **Harness & Environment Improvements**:
  - High-resolution timing support on Windows using `QueryPerformanceCounter`.
  - Windows `.exe` path resolution in Python integration tools.
  - Automatic `cpu_model` detection on Windows via `winreg`.
  - CMake and AddressSanitizer/UndefinedBehaviorSanitizer integration in GitHub Actions CI.

## v0.1.0 - frozen baseline

First complete end-to-end version.

- Cache simulator: direct-mapped, N-way set-associative and fully associative mapping;
  LRU / FIFO / Random replacement; write-back + write-allocate; 3C miss classification
  (compulsory / capacity / conflict); text, CSV and JSON output.
- Address-trace reader and a synthetic matrix-multiplication trace generator
  (ijk, ikj, jik, jki, kij, kji, blocked).
- Real benchmark: five matmul kernels (ijk, ikj, jki, blocked, ijk_bt) built at
  -O0 / -O1 / -O2 / -O3 / -O3 -march=native, with built-in correctness verification.
- Python pipeline: simulator sweep, benchmark runner, `perf stat` wrapper, Matplotlib figures.
- 271 C++ unit checks, 15 pytest integration tests, GitHub Actions CI.
- Pinned dependencies (`requirements.txt`) and a fully resolved lock (`requirements.lock`).
