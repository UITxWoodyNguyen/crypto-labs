#!/usr/bin/env python3
"""Lab 4 benchmark statistics & plotting (exact Student-t 95% CI error bars).

Reads Output/{windows,ubuntu}/benchmarks/benchmark_results.csv (or explicit --csv
files), computes mean, median, std-dev, and exact Student-t 95% confidence
intervals for throughput (MiB/s) and per-operation latency (ms/op), exports
summary CSVs, and renders 300-DPI PNG plots with 95% CI error bars.
"""
import argparse
import os
import platform
import shutil
import sys
import numpy as np
import pandas as pd
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Patch
from matplotlib.lines import Line2D

try:
    from scipy import stats as _scipy_stats
except ImportError:
    _scipy_stats = None


_T_CRIT_95 = {
    1: 12.706, 2: 4.303, 3: 3.182, 4: 2.776, 5: 2.571, 6: 2.447,
    7: 2.365, 8: 2.306, 9: 2.262, 10: 2.228, 11: 2.201, 12: 2.179,
    13: 2.160, 14: 2.145, 15: 2.131, 16: 2.120, 17: 2.110, 18: 2.101,
    19: 2.093, 20: 2.086, 21: 2.080, 22: 2.074, 23: 2.069, 24: 2.064,
    25: 2.060, 26: 2.056, 27: 2.052, 28: 2.048, 29: 2.045, 30: 2.042,
}


def t_critical_95(df_val: int) -> float:
    if df_val <= 0:
        return 0.0
    if _scipy_stats is not None:
        return float(_scipy_stats.t.ppf(0.975, df_val))
    if df_val <= 30:
        return _T_CRIT_95[df_val]
    if df_val < 40:
        return 2.042
    if df_val < 60:
        return 2.021
    if df_val < 120:
        return 2.000
    return 1.980


def summarize_series(x: pd.Series) -> pd.Series:
    n = int(len(x))
    m = float(x.mean()) if n > 0 else 0.0
    sd = float(x.std(ddof=1)) if n > 1 else 0.0
    h = t_critical_95(n - 1) * sd / np.sqrt(n) if n > 1 else 0.0
    return pd.Series({
        "N": n,
        "mean": m,
        "median": float(x.median()) if n > 0 else 0.0,
        "std": sd,
        "ci95_low": m - h,
        "ci95_high": m + h,
        "ci95_halfwidth": h,
    })


ALGO_ORDER = ["sha256", "sha512", "sha3-256", "sha3-512"]
ALGO_COLORS = {
    "sha256": "#4c72b0",
    "sha512": "#dd8452",
    "sha3-256": "#55a868",
    "sha3-512": "#c44e52",
}
OS_COLORS = {
    "ubuntu": "#4c72b0",
    "windows": "#dd8452",
}


def load_data(root: str, csv_paths: list[str] | None) -> pd.DataFrame:
    dfs = []
    sources = []
    if csv_paths:
        sources = csv_paths
    else:
        for os_name in ["windows", "ubuntu"]:
            p = os.path.join(root, os_name, "benchmarks", "benchmark_results.csv")
            if os.path.exists(p):
                sources.append(p)
    if not sources:
        raise SystemExit("No benchmark_results.csv found - run scripts/run_tests_and_bench.* first")

    for p in sources:
        d = pd.read_csv(p)
        legacy_cols = []
        if "ops_per_block" not in d.columns:
            d["ops_per_block"] = 1
            legacy_cols.append("ops_per_block")
        if "block_bytes" not in d.columns:
            d["block_bytes"] = d["size_bytes"]
            legacy_cols.append("block_bytes")
        if "block_elapsed_ms" not in d.columns:
            d["block_elapsed_ms"] = d["elapsed_ms"]
            legacy_cols.append("block_elapsed_ms")
        if "warmup_sec" not in d.columns:
            d["warmup_sec"] = np.nan
            legacy_cols.append("warmup_sec")
        if "data_seed" not in d.columns:
            d["data_seed"] = "legacy"
            legacy_cols.append("data_seed")
        if legacy_cols:
            os_vals = sorted(d["os"].unique()) if "os" in d.columns else [p]
            print(f"WARNING: legacy CSV schema in {p} (os={os_vals}); filled defaults for {legacy_cols}", file=sys.stderr)
        dfs.append(d)

    df = pd.concat(dfs, ignore_index=True)
    size_order = [s for s in ["1MB", "100MB", "1GB"] if s in set(df["size_label"])]
    extra_sizes = [s for s in sorted(df["size_label"].unique()) if s not in size_order]
    df["size_label"] = pd.Categorical(df["size_label"], categories=size_order + extra_sizes, ordered=True)
    return df


def plot_grouped_ci_grid(
    stats_df: pd.DataFrame,
    os_list: list[str],
    io_modes: list[str],
    size_order: list[str],
    ylabel: str,
    title: str,
    out_path: str,
    log_y: bool = False,
) -> None:
    nrows = max(len(os_list), 1)
    ncols = max(len(io_modes), 1)
    fig, axes = plt.subplots(
        nrows, ncols, figsize=(6.2 * ncols, 4.3 * nrows),
        sharex=True, sharey=True, squeeze=False
    )

    n_algos = len(ALGO_ORDER)
    bar_width = 0.78 / n_algos
    x_base = np.arange(len(size_order))

    for r_idx, os_name in enumerate(os_list):
        for c_idx, io_mode in enumerate(io_modes):
            ax = axes[r_idx][c_idx]
            sub = stats_df[(stats_df["os"] == os_name) & (stats_df["io_mode"] == io_mode)]
            for a_idx, algo in enumerate(ALGO_ORDER):
                offset = (a_idx - (n_algos - 1) / 2.0) * bar_width
                means, errs = [], []
                for s_lbl in size_order:
                    row = sub[(sub["algorithm"] == algo) & (sub["size_label"] == s_lbl)]
                    if len(row):
                        means.append(float(row["mean"].iloc[0]))
                        errs.append(float(row["ci95_halfwidth"].iloc[0]))
                    else:
                        means.append(np.nan)
                        errs.append(0.0)
                ax.bar(
                    x_base + offset,
                    means,
                    width=bar_width * 0.94,
                    yerr=errs,
                    capsize=3.5,
                    error_kw={"elinewidth": 1.2, "ecolor": "#222222", "capthick": 1.1},
                    color=ALGO_COLORS[algo],
                    edgecolor="#222222",
                    linewidth=0.5,
                    alpha=0.9,
                    label=algo if (r_idx == 0 and c_idx == 0) else None,
                    zorder=3,
                )
            ax.set_title(f"os = {os_name} | io_mode = {io_mode}", fontsize=11, fontweight="bold")
            ax.set_xticks(x_base)
            ax.set_xticklabels(size_order)
            ax.grid(axis="y", linestyle="--", alpha=0.45, zorder=0)
            ax.spines["top"].set_visible(False)
            ax.spines["right"].set_visible(False)
            if log_y:
                ax.set_yscale("log")
            if r_idx == nrows - 1:
                ax.set_xlabel("File size", fontsize=10)
            if c_idx == 0:
                ax.set_ylabel(ylabel, fontsize=10)

    handles = [Patch(facecolor=ALGO_COLORS[a], edgecolor="#222222", label=a) for a in ALGO_ORDER]
    fig.legend(handles=handles, title="Algorithm", loc="center right", bbox_to_anchor=(1.0, 0.5), frameon=False)
    fig.suptitle(title, fontsize=13, fontweight="bold", y=0.99)
    fig.tight_layout(rect=[0.0, 0.0, 0.89, 0.95])
    fig.savefig(out_path, dpi=300, bbox_inches="tight")
    plt.close(fig)
    print(f"Wrote {out_path}")


def plot_100mb_stability_with_ci(df: pd.DataFrame, out_path: str) -> None:
    sub = df[df["size_label"] == "100MB"]
    if sub.empty:
        return
    os_list = [o for o in ["windows", "ubuntu"] if o in set(sub["os"])]
    algos = [a for a in ALGO_ORDER if a in set(sub["algorithm"])]
    if not os_list or not algos:
        return

    fig, ax = plt.subplots(figsize=(10.5, 6.0))
    n_os = len(os_list)
    width = 0.34 if n_os == 2 else 0.5
    positions = np.arange(len(algos))

    for o_idx, os_name in enumerate(os_list):
        shift = (o_idx - (n_os - 1) / 2.0) * (width + 0.04)
        color = OS_COLORS.get(os_name, "#8c564b")
        box_data = []
        box_pos = []
        means, cis = [], []
        for a_idx, algo in enumerate(algos):
            vals = sub[(sub["os"] == os_name) & (sub["algorithm"] == algo)]["throughput_mbps"].dropna()
            if len(vals):
                box_data.append(vals.values)
                box_pos.append(positions[a_idx] + shift)
                s = summarize_series(vals)
                means.append(s["mean"])
                cis.append(s["ci95_halfwidth"])

        bp = ax.boxplot(
            box_data,
            positions=box_pos,
            widths=width * 0.85,
            patch_artist=True,
            showfliers=True,
            flierprops={"marker": "o", "markersize": 4, "alpha": 0.65, "markerfacecolor": color, "markeredgecolor": "#222222"},
            medianprops={"color": "#111111", "linewidth": 1.6},
            whiskerprops={"color": "#333333", "linewidth": 1.1},
            capprops={"color": "#333333", "linewidth": 1.1},
            boxprops={"facecolor": color, "edgecolor": "#222222", "alpha": 0.55},
        )
        ax.errorbar(
            box_pos,
            means,
            yerr=cis,
            fmt="D",
            color="#111111",
            markerfacecolor="white",
            markeredgecolor="#111111",
            markersize=5.5,
            elinewidth=1.6,
            capsize=4.5,
            capthick=1.3,
            zorder=5,
        )

    ax.set_xticks(positions)
    ax.set_xticklabels(algos, fontsize=10.5)
    ax.set_xlabel("Algorithm", fontsize=11)
    ax.set_ylabel("Throughput (MiB/s)", fontsize=11)
    ax.set_title("100 MB Throughput Distribution & Mean +/- 95% Student-t CI (Windows vs Ubuntu)", fontsize=12.5, fontweight="bold")
    ax.grid(axis="y", linestyle="--", alpha=0.45)
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)

    legend_handles = [Patch(facecolor=OS_COLORS.get(o, "#8c564b"), edgecolor="#222222", alpha=0.65, label=o) for o in os_list]
    legend_handles.append(Line2D([0], [0], marker="D", color="#111111", markerfacecolor="white", markersize=6, linewidth=1.6, label="Mean +/- 95% CI"))
    ax.legend(handles=legend_handles, loc="upper right", frameon=True)

    fig.tight_layout()
    fig.savefig(out_path, dpi=300, bbox_inches="tight")
    plt.close(fig)
    print(f"Wrote {out_path}")


def main() -> int:
    script_dir = os.path.dirname(os.path.abspath(__file__))
    default_root = os.path.abspath(os.path.join(script_dir, "..", "Output"))
    current_os = "windows" if platform.system().lower() == "windows" else "ubuntu"
    default_out = os.path.join(default_root, current_os, "benchmarks")

    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--root", default=default_root, help="Lab 4 Output directory")
    ap.add_argument("--out-dir", default=default_out, help="Directory to write CSV summaries and PNGs")
    ap.add_argument("--csv", nargs="+", help="Explicit benchmark_results.csv path(s)")
    ap.add_argument("--sync-docs-images", help="Optional directory (e.g. ../docs/image/lab4) to copy generated PNGs into")
    args = ap.parse_args()

    os.makedirs(args.out_dir, exist_ok=True)
    df = load_data(args.root, args.csv)

    size_order = [str(c) for c in df["size_label"].cat.categories]
    os_list = [o for o in ["windows", "ubuntu"] if o in set(df["os"])]
    io_modes = [m for m in ["stream", "mmap"] if m in set(df["io_mode"])]

    keys = ["os", "algorithm", "io_mode", "size_label"]
    tp_stats = df.groupby(keys, observed=True)["throughput_mbps"].apply(summarize_series).unstack()
    meta = df.groupby(keys, observed=True)[["ops_per_block", "block_bytes"]].first()
    summary = pd.concat([meta, tp_stats], axis=1).round(2)
    summary["ops_per_block"] = summary["ops_per_block"].astype(int)
    summary["block_bytes"] = summary["block_bytes"].astype(int)
    summary["N"] = summary["N"].astype(int)
    summary.to_csv(os.path.join(args.out_dir, "statistical_summary.csv"))

    lat_stats = df.groupby(keys, observed=True)["elapsed_ms"].apply(summarize_series).unstack()
    lat = pd.concat([df.groupby(keys, observed=True)[["ops_per_block"]].first(), lat_stats], axis=1).round(4)
    lat["ops_per_block"] = lat["ops_per_block"].astype(int)
    lat["N"] = lat["N"].astype(int)
    lat.to_csv(os.path.join(args.out_dir, "latency_ms.csv"))

    m = df.groupby(keys, observed=True)["throughput_mbps"].mean().reset_index()
    piv = m.pivot_table(index=["os", "io_mode", "size_label"], columns="algorithm", values="throughput_mbps", observed=True)
    ratios = pd.DataFrame({
        "sha256/sha3-256": piv["sha256"] / piv["sha3-256"],
        "sha512/sha3-512": piv["sha512"] / piv["sha3-512"],
        "sha256/sha512": piv["sha256"] / piv["sha512"],
    }).round(2)
    ratios.to_csv(os.path.join(args.out_dir, "sha2_vs_sha3_ratios.csv"))

    io = m.pivot_table(index=["os", "algorithm", "size_label"], columns="io_mode", values="throughput_mbps", observed=True)
    if {"stream", "mmap"} <= set(io.columns):
        io["mmap_vs_stream_%"] = ((io["mmap"] / io["stream"] - 1.0) * 100.0).round(1)
        io.to_csv(os.path.join(args.out_dir, "stream_vs_mmap.csv"))

    if "cpu_ms" in df.columns:
        df["cpu_util_%"] = np.where(df["elapsed_ms"] > 0, df["cpu_ms"] / df["elapsed_ms"] * 100.0, np.nan)
        cpu = df.groupby(keys, observed=True)["cpu_util_%"].mean().unstack("io_mode").round(1)
        cpu.to_csv(os.path.join(args.out_dir, "cpu_utilization.csv"))

    tp_plot_df = summary.reset_index()
    lat_plot_df = lat.reset_index()

    tp_png = os.path.join(args.out_dir, "throughput_comparison.png")
    lat_png = os.path.join(args.out_dir, "latency_comparison.png")
    box_png = os.path.join(args.out_dir, "os_stability_boxplot_100MB.png")

    plot_grouped_ci_grid(
        tp_plot_df, os_list, io_modes, size_order,
        ylabel="Throughput (MiB/s)",
        title="Hash Throughput: SHA-2 vs SHA-3, Stream vs Mmap (Error Bars = 95% Student-t CI)",
        out_path=tp_png,
        log_y=False,
    )
    plot_grouped_ci_grid(
        lat_plot_df, os_list, io_modes, size_order,
        ylabel="Latency (ms/op, log scale)",
        title="Per-Operation Hash Latency: SHA-2 vs SHA-3 (Error Bars = 95% Student-t CI)",
        out_path=lat_png,
        log_y=True,
    )
    plot_100mb_stability_with_ci(df, box_png)

    if args.sync_docs_images:
        os.makedirs(args.sync_docs_images, exist_ok=True)
        for p in [tp_png, lat_png, box_png]:
            if os.path.exists(p):
                dst = os.path.join(args.sync_docs_images, os.path.basename(p))
                shutil.copy2(p, dst)
                print(f"Synced {dst}")

    if summary["N"].min() < 30:
        print("WARNING: fewer than 30 runs in some cases - the lab requires N >= 30", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
