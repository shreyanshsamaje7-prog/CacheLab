"""End-to-end tests: exercise the compiled binaries and the Python tooling.

Run `make all` first (or use `make pytest`, which does).
"""
from __future__ import annotations

import csv
import io
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
CACHESIM = ROOT / "build" / "cachesim"
BENCH = ROOT / "build" / "matmul_bench_O2"


def _need(binary: Path) -> Path:
    if not binary.exists():
        if binary.with_suffix(".exe").exists():
            return binary.with_suffix(".exe")
        pytest.fail(f"{binary} missing - run `make all` first")
    return binary


def sim(*args: str, check: bool = True) -> subprocess.CompletedProcess:
    return subprocess.run([str(_need(CACHESIM)), *args], capture_output=True, text=True, check=check)


def sim_json(*args: str) -> dict:
    return json.loads(sim(*args, "--format", "json").stdout)


# ---------------------------------------------------------------- cachesim CLI


def test_trace_file_hit_miss_counts(tmp_path):
    trace = tmp_path / "t.trace"
    # 4 sequential 8-byte reads in one 64 B line, a write to the same line, then a new line.
    trace.write_text("# demo\nR 0x0\nR 0x8\nR 0x10\nR 0x18\nW 0x20\nR 0x40\n")
    out = sim_json("--size", "1024", "--block", "64", "--ways", "1", "--trace", str(trace))
    s = out["stats"]
    assert (s["accesses"], s["hits"], s["misses"]) == (6, 4, 2)
    assert (s["reads"], s["writes"]) == (5, 1)
    assert s["compulsory"] == 2 and s["capacity"] == 0 and s["conflict"] == 0


def test_matmul_generator_access_count():
    out = sim_json("--gen", "matmul", "--n", "8", "--order", "ikj")
    assert out["stats"]["accesses"] == 4 * 8**3
    assert out["stats"]["writes"] == 8**3


def test_loop_order_locality_ranking():
    rates = {o: sim_json("--size", "4096", "--ways", "4", "--gen", "matmul", "--n", "32", "--order", o, "--tile", "8")["stats"]["hit_rate"]
             for o in ["ikj", "ijk", "jki", "blocked"]}
    assert rates["ikj"] > rates["ijk"] > rates["jki"]
    assert rates["blocked"] > rates["ijk"]


def test_csv_output_is_parseable():
    rows = list(csv.DictReader(io.StringIO(sim("--gen", "matmul", "--n", "8", "--format", "csv").stdout)))
    assert len(rows) == 1
    r = rows[0]
    assert int(r["hits"]) + int(r["misses"]) == int(r["accesses"])
    assert int(r["compulsory"]) + int(r["capacity"]) + int(r["conflict"]) == int(r["misses"])


@pytest.mark.parametrize("args", [
    ["--ways", "3", "--gen", "matmul"],               # ways not a power of two
    ["--size", "1000", "--gen", "matmul"],            # size not a power of two
    ["--gen", "matmul", "--order", "xyz"],            # unknown loop order
    ["--policy", "mru", "--gen", "matmul"],           # unknown policy
    ["--ways", "4"],                                  # no workload
    ["--trace", "/does/not/exist"],                   # missing file
])
def test_bad_arguments_exit_2(args):
    p = sim(*args, check=False)
    assert p.returncode == 2
    assert "error" in p.stderr


def test_malformed_trace_reports_line_number(tmp_path):
    trace = tmp_path / "bad.trace"
    trace.write_text("R 0x0\nR nonsense\n")
    p = sim("--trace", str(trace), check=False)
    assert p.returncode == 2
    assert "bad.trace:2" in p.stderr


# ---------------------------------------------------------------- benchmark


def test_benchmark_kernels_agree():
    out = subprocess.run([str(_need(BENCH)), "--n", "48", "--reps", "1", "--tile", "16", "--label", "test"],
                         capture_output=True, text=True, check=True).stdout
    rows = list(csv.DictReader(io.StringIO(out)))
    assert {r["kernel"] for r in rows} == {"ijk", "ikj", "jki", "blocked", "ijk_bt"}
    assert all(r["verified"] == "yes" for r in rows)
    sums = [float(r["checksum"]) for r in rows]
    assert max(sums) - min(sums) < 1e-6 * abs(sums[0])
    assert all(float(r["min_ms"]) > 0 for r in rows)


def test_benchmark_rejects_unknown_kernel():
    p = subprocess.run([str(_need(BENCH)), "--kernels", "nope"], capture_output=True, text=True)
    assert p.returncode == 2 and "unknown kernel" in p.stderr


# ---------------------------------------------------------------- python tooling


def test_parse_perf_output():
    from analysis.run_perf import parse_perf_output

    sample = (
        "1234567,,cycles:u,100000,100.00,,\n"
        "89,,instructions:u,100000,100.00,1.20,insn per cycle\n"
        "<not supported>,,L1-dcache-loads,0,100.00,,\n"
        "<not counted>,,LLC-loads,0,0.00,,\n"
        "# comment\n\n"
    )
    got = {r["event"]: r for r in parse_perf_output(sample)}
    assert got["cycles"]["value"] == 1234567 and got["cycles"]["percent"] == 100.0
    assert got["instructions"]["value"] == 89
    assert got["L1-dcache-loads"]["value"] is None
    assert got["LLC-loads"]["value"] is None


def test_sweep_and_plot_pipeline(tmp_path):
    env_cwd = str(ROOT)
    csv_path = tmp_path / "sim_sweep.csv"
    subprocess.run([sys.executable, "-m", "analysis.run_sim_sweep", "--quick", "--n", "24", "--out", str(csv_path)],
                   cwd=env_cwd, check=True, capture_output=True)
    assert csv_path.exists()
    figs = tmp_path / "figs"
    subprocess.run([sys.executable, "-m", "analysis.plot_results", "--results", str(tmp_path), "--out", str(figs)],
                   cwd=env_cwd, check=True, capture_output=True)
    assert (figs / "sim_hit_rate_vs_size.png").stat().st_size > 5_000
    assert (figs / "sim_miss_types.png").exists()


def test_two_level_hierarchy_json_output():
    out = sim_json("--size", "8192", "--ways", "4", "--l2-size", "65536", "--l2-ways", "8",
                   "--gen", "matmul", "--n", "16", "--order", "ikj")
    assert "hierarchy" in out
    assert out["hierarchy"]["policy"] == "NINE"
    assert "l1_stats" in out and "l2_stats" in out and "amat" in out
    amat_info = out["amat"]
    assert amat_info["amat_cycles"] > 0
    l1_mr = out["l1_stats"]["miss_rate"]
    l2_mr = out["l2_stats"]["miss_rate"]
    expected_amat = 4.0 + l1_mr * (14.0 + l2_mr * 150.0)
    assert abs(amat_info["amat_cycles"] - expected_amat) < 1e-6


def test_two_level_hierarchy_csv_output():
    proc = sim("--size", "8192", "--ways", "4", "--l2-size", "65536", "--l2-ways", "8",
               "--gen", "matmul", "--n", "16", "--order", "ikj", "--format", "csv")
    rows = list(csv.DictReader(io.StringIO(proc.stdout)))
    assert len(rows) == 1
    row = rows[0]
    assert row["l1_size"] == "8192"
    assert row["l2_size"] == "65536"
    assert float(row["amat"]) > 0

