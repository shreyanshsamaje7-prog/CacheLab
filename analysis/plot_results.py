#!/usr/bin/env python3
"""Turn results/*.csv into figures under results/figures/.

Simulated results (sim_sweep.csv) and real measurements (bench.csv, perf.csv)
are drawn in separate figures on purpose: a simulator models an idealised cache,
real hardware has prefetchers, multiple cache levels, out-of-order execution...
Never present one as evidence for the other without saying so.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import pandas as pd  # noqa: E402

from analysis.common import FIGURES, RESULTS  # noqa: E402

ORDER_COLORS = {"ijk": "#4C72B0", "ikj": "#55A868", "jki": "#C44E52", "blocked": "#8172B3", "ijk_bt": "#CCB974"}
WAY_LABEL = {1: "direct-mapped", 2: "2-way", 4: "4-way", 8: "8-way", 0: "fully assoc."}
plt.rcParams.update({"figure.dpi": 130, "axes.grid": True, "grid.alpha": 0.3, "axes.spines.top": False,
                     "axes.spines.right": False, "font.size": 9})


def kib(size_bytes: int) -> str:
    return f"{size_bytes // 1024} KiB" if size_bytes >= 1024 else f"{size_bytes} B"


def save(fig, name: str, outdir: Path, made: list[Path]) -> None:
    outdir.mkdir(parents=True, exist_ok=True)
    path = outdir / name
    fig.tight_layout()
    fig.savefig(path, bbox_inches="tight")
    plt.close(fig)
    made.append(path)


def load_sim(path: Path) -> pd.DataFrame | None:
    if not path.exists():
        return None
    df = pd.read_csv(path)
    # Normalise: effective ways -> "0 means fully associative" label for plotting.
    df["num_lines"] = df["size_bytes"] // df["block_bytes"]
    df["ways_label"] = df.apply(lambda r: 0 if r["ways"] == r["num_lines"] else int(r["ways"]), axis=1)
    return df


# ------------------------------------------------------------------ simulator figures


def fig_hit_rate_vs_size(df, outdir, made):
    g = df[(df.experiment == "grid") & (df.policy == "LRU")]
    orders = [o for o in ["ijk", "ikj", "jki", "blocked"] if o in set(g.order)]
    fig, axes = plt.subplots(1, len(orders), figsize=(3.2 * len(orders), 3.2), sharey=True)
    axes = [axes] if len(orders) == 1 else axes
    for ax, order in zip(axes, orders):
        for ways in sorted(g.ways_label.unique(), key=lambda w: (w == 0, w)):
            s = g[(g.order == order) & (g.ways_label == ways)].sort_values("size_bytes")
            ax.plot(s.size_bytes / 1024, s.hit_rate * 100, marker="o", ms=3.5, label=WAY_LABEL.get(ways, f"{ways}-way"))
        ax.set_xscale("log", base=2)
        ax.set_xticks(sorted(g.size_bytes.unique()) and [x / 1024 for x in sorted(g.size_bytes.unique())])
        ax.set_xticklabels([f"{x / 1024:g}" for x in sorted(g.size_bytes.unique())], rotation=45)
        ax.set_title(f"loop order: {order}")
        ax.set_xlabel("cache size (KiB)")
    axes[0].set_ylabel("hit rate (%)")
    axes[-1].legend(title="mapping", fontsize=7, loc="lower right")
    n = int(g.n.iloc[0])
    fig.suptitle(f"SIMULATED hit rate vs. cache size - {n}x{n} matmul, 64 B lines, LRU", fontsize=10, y=1.02)
    save(fig, "sim_hit_rate_vs_size.png", outdir, made)


def fig_associativity(df, outdir, made, focus_size):
    g = df[(df.experiment == "grid") & (df.policy == "LRU") & (df.size_bytes == focus_size)]
    if g.empty:
        return
    orders = [o for o in ["ijk", "ikj", "jki", "blocked"] if o in set(g.order)]
    ways_list = sorted(g.ways_label.unique(), key=lambda w: (w == 0, w))
    fig, ax = plt.subplots(figsize=(6.2, 3.4))
    width = 0.8 / len(orders)
    for i, order in enumerate(orders):
        vals = [g[(g.order == order) & (g.ways_label == w)].hit_rate.iloc[0] * 100 for w in ways_list]
        ax.bar([x + i * width for x in range(len(ways_list))], vals, width, label=order, color=ORDER_COLORS[order])
    ax.set_xticks([x + width * (len(orders) - 1) / 2 for x in range(len(ways_list))])
    ax.set_xticklabels([WAY_LABEL.get(w, f"{w}-way") for w in ways_list])
    ax.set_ylabel("hit rate (%)")
    ax.set_ylim(max(0, g.hit_rate.min() * 100 - 10), 100)
    ax.set_title(f"SIMULATED: effect of associativity ({kib(focus_size)} cache, LRU)")
    ax.legend(title="loop order", fontsize=7)
    save(fig, "sim_associativity.png", outdir, made)


def fig_miss_types(df, outdir, made, focus_size):
    g = df[(df.experiment == "grid") & (df.policy == "LRU") & (df.size_bytes == focus_size)]
    ways_list = [w for w in [1, 4, 0] if w in set(g.ways_label)]
    orders = [o for o in ["ijk", "ikj", "jki", "blocked"] if o in set(g.order)]
    if not ways_list or not orders:
        return
    fig, axes = plt.subplots(1, len(ways_list), figsize=(3.0 * len(ways_list), 3.2), sharey=True)
    axes = [axes] if len(ways_list) == 1 else axes
    for ax, w in zip(axes, ways_list):
        bottoms = [0.0] * len(orders)
        for col, color in [("compulsory", "#8DA0CB"), ("capacity", "#E5C494"), ("conflict", "#FC8D62")]:
            vals = [g[(g.order == o) & (g.ways_label == w)][col].iloc[0] / g[(g.order == o) & (g.ways_label == w)].accesses.iloc[0] * 100
                    for o in orders]
            ax.bar(orders, vals, bottom=bottoms, label=col, color=color)
            bottoms = [b + v for b, v in zip(bottoms, vals)]
        ax.set_title(WAY_LABEL.get(w, f"{w}-way"))
    axes[0].set_ylabel("misses (% of all accesses)")
    axes[-1].legend(fontsize=7, title="miss type (3C)")
    fig.suptitle(f"SIMULATED miss breakdown ({kib(focus_size)} cache, LRU)", fontsize=10, y=1.02)
    save(fig, "sim_miss_types.png", outdir, made)


def fig_policy(df, outdir, made):
    g = df[df.experiment == "policy"]
    if g.empty:
        return
    orders = [o for o in ["ijk", "ikj", "jki", "blocked"] if o in set(g.order)]
    policies = ["LRU", "FIFO", "Random"]
    fig, ax = plt.subplots(figsize=(5.6, 3.2))
    width = 0.8 / len(policies)
    for i, pol in enumerate(policies):
        vals = [g[(g.order == o) & (g.policy == pol)].hit_rate.iloc[0] * 100 for o in orders]
        ax.bar([x + i * width for x in range(len(orders))], vals, width, label=pol)
    ax.set_xticks([x + width for x in range(len(orders))])
    ax.set_xticklabels(orders)
    ax.set_ylabel("hit rate (%)")
    ax.set_ylim(max(0, g.hit_rate.min() * 100 - 10), 100)
    r = g.iloc[0]
    ax.set_title(f"SIMULATED: replacement policy ({kib(int(r.size_bytes))}, {int(r.ways)}-way)")
    ax.legend(fontsize=7)
    save(fig, "sim_replacement_policy.png", outdir, made)


def fig_sim_tile(df, outdir, made):
    g = df[df.experiment == "tile"]
    if g.empty:
        return
    fig, ax = plt.subplots(figsize=(5.2, 3.2))
    for size, s in g.groupby("size_bytes"):
        s = s.sort_values("tile_param")
        ax.plot(s.tile_param, s.hit_rate * 100, marker="o", label=f"{kib(int(size))} cache")
    ax.set_xscale("log", base=2)
    ax.set_xlabel("tile size (elements)")
    ax.set_ylabel("hit rate (%)")
    ax.set_title("SIMULATED: blocked matmul hit rate vs. tile size (4-way, LRU)")
    ax.legend(fontsize=7)
    save(fig, "sim_tile_sweep.png", outdir, made)


# ------------------------------------------------------------------ real-hardware figures


def machine_caption(results: Path) -> str:
    p = results / "machine.json"
    if not p.exists():
        return ""
    m = json.loads(p.read_text())
    return f"{m.get('cpu_model', 'unknown CPU')} | L1d {m.get('l1d', '?')}, L2 {m.get('l2', '?')} | {m.get('compiler', '')}"


def fig_bench_opt_levels(bench, outdir, made, caption):
    g = bench[bench.experiment == "opt_levels"]
    if g.empty:
        return
    n = int(g.n.max())
    g = g[g.n == n]
    opts = [o for o in ["O0", "O1", "O2", "O3", "O3native"] if o in set(g.label)]
    kernels = [k for k in ["ijk", "ikj", "jki", "blocked", "ijk_bt"] if k in set(g.kernel)]
    fig, ax = plt.subplots(figsize=(6.6, 3.6))
    width = 0.8 / len(kernels)
    for i, k in enumerate(kernels):
        vals = [g[(g.kernel == k) & (g.label == o)].min_ms.iloc[0] for o in opts]
        ax.bar([x + i * width for x in range(len(opts))], vals, width, label=k, color=ORDER_COLORS.get(k))
    ax.set_xticks([x + width * (len(kernels) - 1) / 2 for x in range(len(opts))])
    ax.set_xticklabels(["-" + o.replace("native", " -march=native") for o in opts])
    ax.set_yscale("log")
    ax.set_ylabel("best-of-N time (ms, log scale)")
    ax.set_title(f"MEASURED: kernel time vs. compiler optimisation (n={n})")
    ax.set_ylim(top=ax.get_ylim()[1] * 5)  # head-room so the legend never covers bars
    ax.legend(fontsize=7, ncol=len(kernels), loc="upper left", title="kernel")
    if caption:
        fig.text(0.01, 0.005, caption, fontsize=6, color="gray")
    save(fig, "bench_opt_levels.png", outdir, made)


def fig_bench_scaling(bench, outdir, made, caption):
    g = bench[(bench.experiment == "opt_levels")]
    opt = "O3" if "O3" in set(g.label) else (g.label.iloc[0] if not g.empty else None)
    if opt is None:
        return
    g = g[g.label == opt]
    fig, ax = plt.subplots(figsize=(5.4, 3.4))
    for k in [k for k in ["ijk", "ikj", "jki", "blocked", "ijk_bt"] if k in set(g.kernel)]:
        s = g[g.kernel == k].sort_values("n")
        ax.plot(s.n, s.gflops, marker="o", label=k, color=ORDER_COLORS.get(k))
    ax.set_xscale("log", base=2)
    ax.set_xlabel("matrix dimension n")
    ax.set_ylabel("GFLOP/s (higher is better)")
    ax.set_title(f"MEASURED: throughput vs. problem size (-{opt})")
    ax.legend(fontsize=7)
    if caption:
        fig.text(0.01, 0.005, caption, fontsize=6, color="gray")
    save(fig, "bench_scaling.png", outdir, made)


def fig_bench_tile(bench, outdir, made, caption):
    g = bench[bench.experiment == "tile_sweep"].copy()
    if g.empty:
        return
    g["tile"] = g["tile"].astype(int)
    g = g.sort_values("tile")
    base = bench[(bench.experiment == "opt_levels") & (bench.label == g.label.iloc[0]) & (bench.n == g.n.iloc[0])]
    fig, ax = plt.subplots(figsize=(5.2, 3.3))
    ax.plot(g.tile, g.min_ms, marker="o", color=ORDER_COLORS["blocked"], label="blocked")
    for k in ["ikj", "ijk"]:
        b = base[base.kernel == k]
        if not b.empty:
            ax.axhline(b.min_ms.iloc[0], ls="--", lw=1, color=ORDER_COLORS[k], label=f"{k} (unblocked)")
    ax.set_xscale("log", base=2)
    ax.set_xlabel("tile size (elements)")
    ax.set_ylabel("best-of-N time (ms)")
    ax.set_title(f"MEASURED: blocked kernel vs. tile size (n={int(g.n.iloc[0])}, -{g.label.iloc[0]})")
    ax.legend(fontsize=7)
    if caption:
        fig.text(0.01, 0.005, caption, fontsize=6, color="gray")
    save(fig, "bench_tile_sweep.png", outdir, made)


def fig_perf(perf, outdir, made, caption):
    p = perf.dropna(subset=["value"])
    if p.empty:
        return
    wide = p.pivot_table(index="kernel", columns="event", values="value", aggfunc="first")
    panels = []
    if {"L1-dcache-load-misses", "L1-dcache-loads"} <= set(wide.columns):
        panels.append(("L1d load miss rate (%)", wide["L1-dcache-load-misses"] / wide["L1-dcache-loads"] * 100))
    if {"cache-misses", "cache-references"} <= set(wide.columns):
        panels.append(("cache-misses / cache-references (%)", wide["cache-misses"] / wide["cache-references"] * 100))
    if {"instructions", "cycles"} <= set(wide.columns):
        panels.append(("instructions per cycle (IPC)", wide["instructions"] / wide["cycles"]))
    if not panels:
        return
    fig, axes = plt.subplots(1, len(panels), figsize=(3.4 * len(panels), 3.2))
    axes = [axes] if len(panels) == 1 else axes
    for ax, (title, series) in zip(axes, panels):
        series = series.reindex([k for k in ["ijk", "ikj", "jki", "blocked", "ijk_bt"] if k in series.index])
        ax.bar(series.index, series.values, color=[ORDER_COLORS.get(k) for k in series.index])
        ax.set_title(title, fontsize=8)
    fig.suptitle("MEASURED hardware counters (perf stat)", fontsize=10, y=1.02)
    if caption:
        fig.text(0.01, 0.005, caption, fontsize=6, color="gray")
    save(fig, "perf_counters.png", outdir, made)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--results", type=Path, default=RESULTS)
    ap.add_argument("--out", type=Path, default=FIGURES)
    ap.add_argument("--focus-size", type=int, default=8192, help="cache size (bytes) for single-size figures")
    args = ap.parse_args()

    made: list[Path] = []
    sim = load_sim(args.results / "sim_sweep.csv")
    if sim is not None:
        grid_sizes = sorted(sim[sim.experiment == "grid"].size_bytes.unique())
        focus = min(grid_sizes, key=lambda s: abs(s - args.focus_size)) if grid_sizes else args.focus_size
        if focus != args.focus_size:
            print(f"note: no {args.focus_size} B cache in the sweep; using {focus} B for single-size figures")
        fig_hit_rate_vs_size(sim, args.out, made)
        fig_associativity(sim, args.out, made, focus)
        fig_miss_types(sim, args.out, made, focus)
        fig_policy(sim, args.out, made)
        fig_sim_tile(sim, args.out, made)
    else:
        print("note: sim_sweep.csv not found (run analysis.run_sim_sweep)")

    caption = machine_caption(args.results)
    bench_path = args.results / "bench.csv"
    if bench_path.exists():
        bench = pd.read_csv(bench_path)
        fig_bench_opt_levels(bench, args.out, made, caption)
        fig_bench_scaling(bench, args.out, made, caption)
        fig_bench_tile(bench, args.out, made, caption)
    else:
        print("note: bench.csv not found (run analysis.run_bench)")

    perf_path = args.results / "perf.csv"
    if perf_path.exists():
        fig_perf(pd.read_csv(perf_path), args.out, made, caption)
    else:
        print("note: perf.csv not found (optional; run analysis.run_perf on Linux with perf)")

    for p in made:
        print("wrote", p)


if __name__ == "__main__":
    main()
