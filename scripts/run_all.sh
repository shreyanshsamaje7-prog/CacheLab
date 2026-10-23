#!/usr/bin/env bash
# Full reproducible pipeline: build -> test -> simulate -> benchmark -> (perf) -> plot.
#   scripts/run_all.sh            full run (a few minutes)
#   scripts/run_all.sh --quick    tiny run for smoke tests
set -euo pipefail
cd "$(dirname "$0")/.."

QUICK=""
[[ "${1:-}" == "--quick" ]] && QUICK="--quick"

echo "==> build";            make all
echo "==> C++ unit tests";   make test
echo "==> simulator sweep";  python3 -m analysis.run_sim_sweep $QUICK
echo "==> benchmarks";       python3 -m analysis.run_bench $QUICK
echo "==> perf counters (optional; skipped if perf is unavailable)"
python3 -m analysis.run_perf || true
echo "==> figures";          python3 -m analysis.plot_results
echo
echo "Done. CSVs are in results/, figures in results/figures/."
