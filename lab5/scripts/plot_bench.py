#!/usr/bin/env python3
"""
plot_bench.py - Generate standardized 95% Student-t CI summaries & plots for Lab 5.

Reads raw sigbench JSON files under Output/{windows,ubuntu}/benchmarks/, exports CSV
summary tables under Output/<os>/tables/, renders per-OS plots with 95% Student-t
CI error bars under Output/<os>/plots/, and when BOTH OS datasets exist, generates
cross-OS comparison tables and ratio plots (with first-order error propagation)
under Output/compare/.

Uses matplotlib/numpy/pandas/scipy only (no seaborn).
"""
import argparse
import json
import math
from pathlib import Path
from typing import Dict, List, Tuple

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from scipy import stats

ALGOS = ["ecdsa-p256", "ecdsa-p384", "rsa-pss-3072"]
ALGO_LABELS = {
    "ecdsa-p256": "ECDSA-P256",
    "ecdsa-p384": "ECDSA-P384",
    "rsa-pss-3072": "RSA-PSS-3072",
}
SIZE_LABELS = {
    1024: "1 KiB",
    16384: "16 KiB",
    1048576: "1 MiB",
    8388608: "8 MiB",
}
plt.rcParams.update({
    "figure.dpi": 150,
    "savefig.dpi": 150,
    "axes.grid": True,
    "grid.alpha": 0.3,
    "font.size": 10,
})


def student_t_ci95(values: np.ndarray) -> Tuple[float, float, float, float, float, float]:
    """Return (mean, median, sd, ci_half, ci_lo, ci_hi) using Student's t at 95%."""
    n = len(values)
    mean = float(np.mean(values))
    median = float(np.median(values))
    if n < 2:
        return mean, median, 0.0, 0.0, mean, mean
    sd = float(np.std(values, ddof=1))
    se = sd / math.sqrt(n)
    tcrit = float(stats.t.ppf(0.975, df=n - 1))
    half = tcrit * se
    return mean, median, sd, half, mean - half, mean + half


def load_os_benchmarks(bench_dir: Path, os_tag: str) -> Tuple[pd.DataFrame, pd.DataFrame, Dict[str, dict]]:
    cases = []
    sizes_dict: Dict[str, dict] = {}
    timing_rows = []

    for algo in ALGOS:
        p = bench_dir / f"{os_tag}_{algo}.json"
        if not p.exists():
            continue
        doc = json.loads(p.read_text(encoding="utf-8"))
        for k, v in doc.get("sizes", {}).items():
            sizes_dict[k] = v
        for c in doc.get("cases", []):
            lat_us = np.asarray(c["samples_ns"], dtype=float) / 1e3
            mean_us, med_us, sd_us, ci_us, lo_us, hi_us = student_t_ci95(lat_us)
            ops_samples = 1e6 / np.maximum(lat_us, 1e-12)
            ops_mean, _, ops_sd, ops_ci, _, _ = student_t_ci95(ops_samples)
            mb_s = (c["msg_bytes"] / (1024.0 * 1024.0)) * ops_mean if c["msg_bytes"] > 0 else 0.0
            cases.append({
                "os": os_tag,
                "algo": c["algo"],
                "hash": c["hash"],
                "op": c["op"],
                "msg_bytes": int(c["msg_bytes"]),
                "ops_per_block": int(c["ops_per_block"]),
                "runs": int(c["runs"]),
                "mean_us": mean_us,
                "median_us": med_us,
                "sd_us": sd_us,
                "ci95_half_us": ci_us,
                "ci95_lo_us": lo_us,
                "ci95_hi_us": hi_us,
                "throughput_ops_s": ops_mean,
                "throughput_ops_s_sd": ops_sd,
                "throughput_ops_s_ci95": ops_ci,
                "throughput_mib_s": mb_s,
            })

    for tp in sorted(bench_dir.glob(f"{os_tag}_timing_*.json")):
        doc = json.loads(tp.read_text(encoding="utf-8"))
        algo = doc.get("algo", tp.stem)
        hname = doc.get("hash", "sha256")
        for cat, vals in doc.get("categories_ns", {}).items():
            arr = np.asarray(vals, dtype=float) / 1e3
            mean_us, med_us, sd_us, ci_us, lo_us, hi_us = student_t_ci95(arr)
            timing_rows.append({
                "os": os_tag,
                "algo": algo,
                "hash": hname,
                "category": cat,
                "n": len(arr),
                "mean_us": mean_us,
                "median_us": med_us,
                "sd_us": sd_us,
                "ci95_half_us": ci_us,
                "ci95_lo_us": lo_us,
                "ci95_hi_us": hi_us,
            })

    df_cases = pd.DataFrame(cases)
    if not df_cases.empty:
        df_cases = df_cases.drop_duplicates(subset=["algo", "hash", "op", "msg_bytes"], keep="first")
    return df_cases, pd.DataFrame(timing_rows), sizes_dict


def plot_os(os_dir: Path, os_tag: str) -> pd.DataFrame:
    bench_dir = os_dir / "benchmarks"
    tables_dir = os_dir / "tables"
    plots_dir = os_dir / "plots"
    tables_dir.mkdir(parents=True, exist_ok=True)
    plots_dir.mkdir(parents=True, exist_ok=True)

    df, df_timing, sizes_dict = load_os_benchmarks(bench_dir, os_tag)
    if df.empty:
        print(f"[{os_tag}] No benchmark JSONs found under {bench_dir}")
        return df

    df.sort_values(["op", "algo", "hash", "msg_bytes"]).to_csv(tables_dir / "summary.csv", index=False)
    if sizes_dict:
        pd.DataFrame(sizes_dict).T.reset_index().rename(columns={"index": "algo"}).to_csv(tables_dir / "sizes.csv", index=False)
    if not df_timing.empty:
        df_timing.to_csv(tables_dir / "timing_variance.csv", index=False)

    title_os = "Windows 10" if os_tag == "windows" else "Ubuntu 26.04 LTS"
    colors = {"ecdsa-p256": "#1f77b4", "ecdsa-p384": "#ff7f0e", "rsa-pss-3072": "#2ca02c"}

    # 1. Sign & Verify Latency vs Message Size (SHA-256) with 95% CI error bars
    sub256 = df[(df["hash"] == "sha256") & (df["op"].isin(["sign", "verify"]))]
    if not sub256.empty:
        fig, axes = plt.subplots(1, 2, figsize=(12, 4.8))
        for ax, op_name in zip(axes, ["sign", "verify"]):
            sop = sub256[sub256["op"] == op_name]
            for algo in ALGOS:
                a_df = sop[sop["algo"] == algo].sort_values("msg_bytes")
                if a_df.empty:
                    continue
                x = np.arange(len(a_df))
                ax.errorbar(
                    x, a_df["mean_us"], yerr=a_df["ci95_half_us"],
                    marker="o", capsize=4, lw=1.8, label=ALGO_LABELS.get(algo, algo),
                    color=colors.get(algo),
                )
                ax.set_xticks(x)
                ax.set_xticklabels([SIZE_LABELS.get(int(s), str(s)) for s in a_df["msg_bytes"]])
            ax.set_yscale("log")
            ax.set_title(f"{op_name.capitalize()} Latency (SHA-256) — {title_os}")
            ax.set_xlabel("Message Size")
            ax.set_ylabel("Latency (µs, log scale, 95% Student-t CI)")
            ax.legend()
        fig.tight_layout()
        fig.savefig(plots_dir / "latency_vs_size.png")
        plt.close(fig)

        # 2. Throughput (ops/sec) Sign & Verify
        fig, axes = plt.subplots(1, 2, figsize=(12, 4.8))
        for ax, op_name in zip(axes, ["sign", "verify"]):
            sop = sub256[sub256["op"] == op_name]
            sizes_present = sorted(sop["msg_bytes"].unique())
            x = np.arange(len(sizes_present))
            w = 0.25
            for idx, algo in enumerate(ALGOS):
                a_df = sop[sop["algo"] == algo].set_index("msg_bytes").reindex(sizes_present)
                if a_df["throughput_ops_s"].isna().all():
                    continue
                ax.bar(
                    x + (idx - 1) * w, a_df["throughput_ops_s"], width=w,
                    yerr=a_df["throughput_ops_s_ci95"], capsize=3,
                    label=ALGO_LABELS.get(algo, algo), color=colors.get(algo),
                )
            ax.set_xticks(x)
            ax.set_xticklabels([SIZE_LABELS.get(int(s), str(s)) for s in sizes_present])
            ax.set_yscale("log")
            ax.set_title(f"{op_name.capitalize()} Throughput (SHA-256) — {title_os}")
            ax.set_xlabel("Message Size")
            ax.set_ylabel("Operations / sec (log scale, 95% Student-t CI)")
            ax.legend()
        fig.tight_layout()
        fig.savefig(plots_dir / "throughput_ops_sec.png")
        plt.close(fig)

    # 3. Keygen Latency (log scale) with 95% CI
    kdf = df[df["op"] == "keygen"].copy()
    if not kdf.empty:
        kdf["order"] = kdf["algo"].map({a: i for i, a in enumerate(ALGOS)})
        kdf = kdf.sort_values("order")
        fig, ax = plt.subplots(figsize=(7, 4.5))
        x = np.arange(len(kdf))
        ax.bar(
            x, kdf["mean_us"], yerr=kdf["ci95_half_us"], capsize=5,
            color=[colors.get(a, "#777777") for a in kdf["algo"]], width=0.55,
        )
        ax.set_xticks(x)
        ax.set_xticklabels([ALGO_LABELS.get(a, a) for a in kdf["algo"]])
        ax.set_yscale("log")
        ax.set_ylabel("Latency (µs, log scale, 95% Student-t CI)")
        ax.set_title(f"Key Generation Latency — {title_os}")
        fig.tight_layout()
        fig.savefig(plots_dir / "keygen_latency.png")
        plt.close(fig)

    # 4. Hash Cost Dominance (% share of total sign/verify latency)
    hdf = df[(df["algo"] == "none") & (df["op"] == "hash") & (df["hash"] == "sha256")].set_index("msg_bytes")["mean_us"]
    if not hdf.empty and not sub256.empty:
        fig, axes = plt.subplots(1, 2, figsize=(12, 4.6))
        for ax, op_name in zip(axes, ["sign", "verify"]):
            sop = sub256[sub256["op"] == op_name]
            for algo in ALGOS:
                a_df = sop[sop["algo"] == algo].sort_values("msg_bytes")
                if a_df.empty:
                    continue
                h_vals = a_df["msg_bytes"].map(hdf).to_numpy(dtype=float)
                share = np.clip(100.0 * h_vals / np.maximum(a_df["mean_us"].to_numpy(dtype=float), 1e-9), 0.0, 100.0)
                x = np.arange(len(a_df))
                ax.plot(x, share, marker="s", lw=1.8, label=ALGO_LABELS.get(algo, algo), color=colors.get(algo))
                ax.set_xticks(x)
                ax.set_xticklabels([SIZE_LABELS.get(int(s), str(s)) for s in a_df["msg_bytes"]])
            ax.set_ylim(0, 105)
            ax.set_xlabel("Message Size")
            ax.set_ylabel("SHA-256 Hashing Share (%)")
            ax.set_title(f"Hash Cost Share during {op_name.capitalize()} — {title_os}")
            ax.legend()
        fig.tight_layout()
        fig.savefig(plots_dir / "hash_dominance.png")
        plt.close(fig)

    # 5. Bonus B Timing Variance across verify() categories
    if not df_timing.empty:
        algos_t = sorted(df_timing["algo"].unique())
        fig, axes = plt.subplots(1, len(algos_t), figsize=(6.2 * len(algos_t), 4.6), squeeze=False)
        for ax, algo in zip(axes[0], algos_t):
            sub_t = df_timing[df_timing["algo"] == algo]
            x = np.arange(len(sub_t))
            ax.bar(x, sub_t["mean_us"], yerr=sub_t["ci95_half_us"], capsize=4, color="#4c72b0")
            ax.set_xticks(x)
            ax.set_xticklabels(sub_t["category"], rotation=25, ha="right", fontsize=8.5)
            ax.set_ylabel("Verify Latency (µs, 95% Student-t CI)")
            ax.set_title(f"Verify Timing Categories: {ALGO_LABELS.get(algo, algo)} ({title_os})")
        fig.tight_layout()
        fig.savefig(plots_dir / "timing_variance.png")
        plt.close(fig)

    print(f"[{os_tag}] Wrote tables -> {tables_dir} and plots -> {plots_dir}")
    return df


def plot_cross_os(df_win: pd.DataFrame, df_ubu: pd.DataFrame, compare_dir: Path) -> None:
    compare_dir.mkdir(parents=True, exist_ok=True)
    cols = ["algo", "hash", "op", "msg_bytes", "mean_us", "ci95_half_us", "throughput_ops_s"]
    merged = pd.merge(df_win[cols], df_ubu[cols], on=["algo", "hash", "op", "msg_bytes"], suffixes=("_win", "_ubu"))
    if merged.empty:
        print("[compare] No overlapping benchmark cases between Windows and Ubuntu.")
        return

    # First-order error propagation for ratio R = mu_win / mu_ubu
    r = merged["mean_us_win"] / np.maximum(merged["mean_us_ubu"], 1e-12)
    rel_err = np.sqrt(
        (merged["ci95_half_us_win"] / np.maximum(merged["mean_us_win"], 1e-12)) ** 2
        + (merged["ci95_half_us_ubu"] / np.maximum(merged["mean_us_ubu"], 1e-12)) ** 2
    )
    merged["ratio_win_over_ubu"] = r
    merged["ratio_ci95_half"] = r * rel_err
    merged.sort_values(["op", "algo", "hash", "msg_bytes"]).to_csv(compare_dir / "cross_os_summary.csv", index=False)

    sub = merged[(merged["hash"].isin(["sha256", "none"])) & (merged["algo"] != "none")].copy()
    sub["label"] = sub.apply(
        lambda row: f"{ALGO_LABELS.get(row['algo'], row['algo'])}\n{row['op']} "
                    + (SIZE_LABELS.get(int(row["msg_bytes"]), str(row["msg_bytes"])) if row["msg_bytes"] > 0 else "keygen"),
        axis=1,
    )
    fig, ax = plt.subplots(figsize=(max(10, 0.55 * len(sub)), 5.2))
    x = np.arange(len(sub))
    ax.bar(x, sub["ratio_win_over_ubu"], yerr=sub["ratio_ci95_half"], capsize=3, color="#2b5c8f")
    ax.axhline(1.0, color="#cc3333", linestyle="--", lw=1.2, label="Parity (Win = Ubuntu)")
    ax.set_xticks(x)
    ax.set_xticklabels(sub["label"], rotation=45, ha="right", fontsize=8)
    ax.set_ylabel("Latency Ratio (Windows / Ubuntu, 95% propagated CI)")
    ax.set_title("Lab 5 Cross-OS Latency Ratio (>1.0 => Windows slower than Ubuntu)")
    ax.legend()
    fig.tight_layout()
    fig.savefig(compare_dir / "cross_os_latency_ratio.png")
    plt.close(fig)
    print(f"[compare] Wrote cross-OS summary and ratio plot -> {compare_dir}")


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate Lab 5 95% Student-t CI summaries and plots.")
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent, help="Path to lab5 root directory")
    args = parser.parse_args()

    out_root = args.root / "Output"
    df_win = plot_os(out_root / "windows", "windows")
    df_ubu = plot_os(out_root / "ubuntu", "ubuntu")
    if not df_win.empty and not df_ubu.empty:
        plot_cross_os(df_win, df_ubu, out_root / "compare")


if __name__ == "__main__":
    main()
