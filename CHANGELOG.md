# Changelog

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
