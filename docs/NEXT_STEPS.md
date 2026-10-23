# Next steps: publish and keep building

## 1. Push the frozen baseline to GitHub

The repository already has an initial commit and the tag `v0.1.0` (the frozen baseline).

```bash
unzip cachelab.zip && cd cachelab

# Use YOUR identity for the commit (the baseline was committed with a placeholder author).
git config user.name  "Your Name"
git config user.email "you@example.com"
git commit --amend --reset-author --no-edit
git tag -f -a v0.1.0 -m "CacheLab v0.1.0 - frozen baseline"

# Create an EMPTY repository named `cachelab` on github.com (no README/licence), then:
git remote add origin git@github.com:YOUR_USERNAME/cachelab.git     # or the https URL
git push -u origin main
git push origin v0.1.0
```

Then replace the placeholders:

- `YOUR_USERNAME` in the README CI badge,
- `<YOUR NAME>` in `LICENSE`.

Open the **Actions** tab - the CI workflow should go green on the first push.

## 2. Work on a branch, never on the frozen tag

```bash
git switch -c feature/two-level-cache      # example
# ...code, test (make check), commit...
git push -u origin feature/two-level-cache # open a Pull Request into main
```

`v0.1.0` stays reachable forever (`git checkout v0.1.0`) so you can always show what the baseline looked like.

## 3. Generate YOUR results (this is what makes the project yours)

```bash
scripts/run_all.sh
python3 -m analysis.run_perf --opt O2     # Linux with perf: hardware counters
```

Commit chosen figures to `docs/img/`, fill in the "Your measured results" table in the README, and commit `results/machine.json` contents (as text) alongside.

## 4. Roadmap (good commits / issues to open)

1. **L2 cache + AMAT model** - chain two `Cache` objects, report average memory access time with configurable latencies.
2. **Tree-PLRU and SRRIP replacement** - compare against true LRU; add hand-computed tests.
3. **Stride-prefetcher model** - see how much of the simulator/hardware gap it closes for `jki`.
4. **Valgrind/Lackey trace converter** - run the simulator on real program traces (`valgrind --tool=lackey --trace-mem=yes`).
5. **More workloads** - 2-D stencil, matrix transpose, linked-list vs array traversal, binary search.
6. **Sim-vs-hardware validation chapter** - same loop orders: simulated L1 miss rate vs `perf` L1-dcache-load-misses/loads; write up the discrepancy.
7. **Doxygen/clang-format/clang-tidy** in CI.

## 5. Suggested 5-day schedule if you want to rebuild parts yourself

| Day | Do | Where |
|---|---|---|
| 1 | Re-implement `Cache` (mapping + hits/misses) from the spec, make `tests/test_cache.cpp` pass | `src/cache.cpp` |
| 2 | Trace parser, LRU/FIFO, 3C classification | `src/trace.cpp`, `src/cache.cpp` |
| 3 | Kernels + benchmark harness | `src/matmul.cpp`, `src/bench_main.cpp` |
| 4 | Sweeps, plots, `perf` | `analysis/` |
| 5 | Write-up: your numbers, limitations, polish | README, docs |

Typing the core simulator yourself, even with this version as a reference, is the best preparation for explaining it in an interview.
