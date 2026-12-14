#!/usr/bin/env python3
"""
plot_bench.py - Generate standardized 95% Student-t CI summaries & plots for Lab 6.

Reads raw pqbench JSON files under Output/{windows,ubuntu}/benchmarks/, exports CSV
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

DSA_ALGOS = ["mldsa-44", "mldsa-65", "mldsa-87"]
KEM_ALGOS = ["mlkem-512", "mlkem-768", "mlkem-1024"]
ALL_ALGOS = DSA_ALGOS + KEM_ALGOS

ALGO_LABELS = {
    "mldsa-44": "ML-DSA-44",
    "mldsa-65": "ML-DSA-65",
    "mldsa-87": "ML-DSA-87",
    "mlkem-512": "ML-KEM-512",
    "mlkem-768": "ML-KEM-768",
    "mlkem-1024": "ML-KEM-1024",
    "none": "Hash Baseline",
}

SIZE_LABELS = {
    0: "n/a",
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


def _case_row(os_tag: str, c: dict) -> dict:
    lat_us = np.asarray(c["samples_ns"], dtype=float) / 1e3
    mean_us, med_us, sd_us, ci_us, lo_us, hi_us = student_t_ci95(lat_us)
    ops_samples = 1e6 / np.maximum(lat_us, 1e-12)
    ops_mean, _, ops_sd, ops_ci, _, _ = student_t_ci95(ops_samples)
    mb_s = (c["msg_bytes"] / (1024.0 * 1024.0)) * ops_mean if c["msg_bytes"] > 0 else 0.0
    return {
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
    }


def _cat_rows(glob_pattern: str, bench_dir: Path, os_tag: str) -> pd.DataFrame:
    rows = []
    for tp in sorted(bench_dir.glob(glob_pattern)):
        doc = json.loads(tp.read_text(encoding="utf-8"))
        algo = doc.get("algo", tp.stem)
        for cat, vals in doc.get("categories_ns", {}).items():
            arr = np.asarray(vals, dtype=float) / 1e3
            mean_us, med_us, sd_us, ci_us, lo_us, hi_us = student_t_ci95(arr)
            rows.append({
                "os": os_tag,
                "algo": algo,
                "category": cat,
                "n": len(arr),
                "mean_us": mean_us,
                "median_us": med_us,
                "sd_us": sd_us,
                "ci95_half_us": ci_us,
                "ci95_lo_us": lo_us,
                "ci95_hi_us": hi_us,
            })
    return pd.DataFrame(rows)


def load_os_benchmarks(bench_dir: Path, os_tag: str) -> Tuple[pd.DataFrame, pd.DataFrame, pd.DataFrame, Dict[str, dict]]:
    cases = []
    seen_hash = set()
    sizes_dict: Dict[str, dict] = {}

    for algo in ALL_ALGOS:
        p = bench_dir / f"{os_tag}_{algo}.json"
        if not p.exists():
            continue
        doc = json.loads(p.read_text(encoding="utf-8"))
        for k, v in doc.get("sizes", {}).items():
            sizes_dict[k] = v
        for c in doc.get("cases", []):
            key = (c["algo"], c["hash"], c["op"], int(c["msg_bytes"]))
            if c["algo"] == "none":
                if key in seen_hash:
                    continue
                seen_hash.add(key)
            cases.append(_case_row(os_tag, c))

    df_cases = pd.DataFrame(cases)
    df_timing = _cat_rows(f"{os_tag}_timing_*.json", bench_dir, os_tag)
    df_signdist = _cat_rows(f"{os_tag}_signdist_*.json", bench_dir, os_tag)
    return df_cases, df_timing, df_signdist, sizes_dict


def export_os_tables(os_dir: Path, os_tag: str, df_cases: pd.DataFrame, df_timing: pd.DataFrame, df_signdist: pd.DataFrame, sizes: Dict[str, dict]):
    tdir = os_dir / "tables"
    tdir.mkdir(parents=True, exist_ok=True)
    if not df_cases.empty:
        df_cases.to_csv(tdir / f"{os_tag}_summary.csv", index=False)
    if not df_timing.empty:
        df_timing.to_csv(tdir / f"{os_tag}_timing_summary.csv", index=False)
    if not df_signdist.empty:
        df_signdist.to_csv(tdir / f"{os_tag}_signdist_summary.csv", index=False)
    if sizes:
        rows = []
        for algo, vals in sizes.items():
            row = {"algo": algo}
            row.update(vals)
            rows.append(row)
        pd.DataFrame(rows).to_csv(tdir / f"{os_tag}_sizes.csv", index=False)


def plot_os(os_dir: Path, os_tag: str, df: pd.DataFrame, df_timing: pd.DataFrame, df_signdist: pd.DataFrame, sizes: Dict[str, dict]):
    pdir = os_dir / "plots"
    pdir.mkdir(parents=True, exist_ok=True)
    os_title = "Windows" if os_tag == "windows" else "Ubuntu Linux"

    # 1. ML-DSA sign & verify latency vs payload size (95% Student-t CI)
    dsa_sv = df[df["algo"].isin(DSA_ALGOS) & df["op"].isin(["sign", "verify"])]
    if not dsa_sv.empty:
        fig, axes = plt.subplots(1, 2, figsize=(12, 4.8), sharey=False)
        sizes_list = sorted(dsa_sv["msg_bytes"].unique())
        x = np.arange(len(sizes_list))
        for ax, op in zip(axes, ["sign", "verify"]):
            for algo in DSA_ALGOS:
                sub = dsa_sv[(dsa_sv["algo"] == algo) & (dsa_sv["op"] == op)].set_index("msg_bytes").reindex(sizes_list)
                if sub["mean_us"].isna().all():
                    continue
                ax.errorbar(x, sub["mean_us"] / 1e3, yerr=sub["ci95_half_us"] / 1e3, marker="o", capsize=4, label=ALGO_LABELS[algo])
            if op == "sign":
                for hname, lbl in [("shake256", "SHAKE-256 baseline"), ("sha256", "SHA-256 baseline")]:
                    hsub = df[(df["algo"] == "none") & (df["hash"] == hname)].set_index("msg_bytes").reindex(sizes_list)
                    if not hsub["mean_us"].isna().all():
                        ax.errorbar(x, hsub["mean_us"] / 1e3, yerr=hsub["ci95_half_us"] / 1e3, linestyle="--", marker="s", capsize=3, label=lbl)
            ax.set_xticks(x)
            ax.set_xticklabels([SIZE_LABELS.get(s, str(s)) for s in sizes_list])
            ax.set_yscale("log")
            ax.set_ylabel("Latency (ms, log scale, 95% Student-t CI)")
            ax.set_title(f"{op.capitalize()} Latency vs Message Size")
            ax.legend(fontsize=8)
        fig.suptitle(f"Lab 6 ML-DSA Performance ({os_title}, N={int(dsa_sv['runs'].iloc[0])}, 95% Student-t CI)", fontweight="bold")
        fig.tight_layout()
        fig.savefig(pdir / f"{os_tag}_mldsa_latency.png")
        plt.close(fig)

    # 2. ML-KEM keygen, encaps, decaps latency & throughput (95% CI)
    kem = df[df["algo"].isin(KEM_ALGOS)]
    if not kem.empty:
        ops = ["keygen", "encaps", "decaps"]
        x = np.arange(len(KEM_ALGOS))
        width = 0.25
        fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(12, 4.8))
        for idx, op in enumerate(ops):
            sub = kem[kem["op"] == op].set_index("algo").reindex(KEM_ALGOS)
            ax1.bar(x + (idx - 1) * width, sub["mean_us"], width, yerr=sub["ci95_half_us"], capsize=3, label=op)
            ax2.bar(x + (idx - 1) * width, sub["throughput_ops_s"], width, yerr=sub["throughput_ops_s_ci95"], capsize=3, label=op)
        for ax in (ax1, ax2):
            ax.set_xticks(x)
            ax.set_xticklabels([ALGO_LABELS[a] for a in KEM_ALGOS])
            ax.legend(fontsize=9)
        ax1.set_ylabel("Latency (us, 95% CI)")
        ax1.set_title("ML-KEM Operation Latency")
        ax2.set_ylabel("Throughput (ops/s, 95% CI)")
        ax2.set_title("ML-KEM Operation Throughput")
        fig.suptitle(f"Lab 6 ML-KEM Performance ({os_title}, 95% Student-t CI)", fontweight="bold")
        fig.tight_layout()
        fig.savefig(pdir / f"{os_tag}_mlkem_latency.png")
        plt.close(fig)

    # 3. Artifact size comparison (bytes) vs Lab 5 classical schemes
    if sizes:
        fig, ax = plt.subplots(figsize=(10.5, 4.8))
        labels, pk_b, sig_b = [], [], []
        for a in ALL_ALGOS:
            if a in sizes:
                labels.append(ALGO_LABELS[a])
                pk_b.append(sizes[a].get("raw_public_key_bytes", 0))
                sig_b.append(sizes[a].get("raw_signature_bytes", sizes[a].get("ciphertext_bytes", 0)))
        labels += ["ECDSA-P256", "RSA-PSS-3072"]
        pk_b += [65, 384]
        sig_b += [64, 384]
        x = np.arange(len(labels))
        w = 0.36
        ax.bar(x - w / 2, pk_b, w, label="Public Key (bytes)")
        ax.bar(x + w / 2, sig_b, w, label="Signature / Ciphertext (bytes)")
        ax.set_yscale("log")
        ax.set_xticks(x)
        ax.set_xticklabels(labels, rotation=20, ha="right")
        ax.set_ylabel("Bytes (log scale)")
        ax.set_title(f"Post-Quantum vs Classical Key & Signature/Ciphertext Sizes ({os_title})", fontweight="bold")
        ax.legend()
        fig.tight_layout()
        fig.savefig(pdir / f"{os_tag}_pqc_sizes.png")
        plt.close(fig)

    # 4. Bonus B timing variance
    if not df_timing.empty:
        algos_t = list(df_timing["algo"].unique())
        fig, axes = plt.subplots(1, len(algos_t), figsize=(6.2 * len(algos_t), 4.6))
        if len(algos_t) == 1:
            axes = [axes]
        for ax, algo in zip(axes, algos_t):
            sub = df_timing[df_timing["algo"] == algo]
            y = np.arange(len(sub))
            ax.barh(y, sub["mean_us"], xerr=sub["ci95_half_us"], capsize=3)
            ax.set_yticks(y)
            ax.set_yticklabels(sub["category"])
            ax.set_xlabel("Single-op latency (us, 95% Student-t CI)")
            ax.set_title(f"{ALGO_LABELS.get(algo, algo)} (n={int(sub['n'].iloc[0])})")
        fig.suptitle(f"Bonus B: Timing Variance Study ({os_title}, 95% Student-t CI)", fontweight="bold")
        fig.tight_layout()
        fig.savefig(pdir / f"{os_tag}_timing_variance.png")
        plt.close(fig)

    # 5. Rejection-sampling distribution study
    if not df_signdist.empty:
        fig, ax = plt.subplots(figsize=(8.2, 4.0))
        y = np.arange(len(df_signdist))
        ax.barh(y, df_signdist["mean_us"], xerr=df_signdist["ci95_half_us"], capsize=4)
        ax.set_yticks(y)
        ax.set_yticklabels(df_signdist["category"])
        ax.set_xlabel("Single-call ML-DSA Sign Latency (us, 95% Student-t CI)")
        ax.set_title(f"ML-DSA Rejection-Sampling Mode Comparison ({os_title})", fontweight="bold")
        fig.tight_layout()
        fig.savefig(pdir / f"{os_tag}_signdist.png")
        plt.close(fig)


def compare_os(out_root: Path, df_win: pd.DataFrame, df_lin: pd.DataFrame):
    cdir = out_root / "compare"
    cdir.mkdir(parents=True, exist_ok=True)
    m = pd.merge(
        df_win,
        df_lin,
        on=["algo", "hash", "op", "msg_bytes"],
        suffixes=("_win", "_lin"),
    )
    if m.empty:
        return
    m["ratio_win_over_lin"] = m["mean_us_win"] / np.maximum(m["mean_us_lin"], 1e-12)
    # First-order error propagation for R = A / B
    rel_win = m["ci95_half_us_win"] / np.maximum(m["mean_us_win"], 1e-12)
    rel_lin = m["ci95_half_us_lin"] / np.maximum(m["mean_us_lin"], 1e-12)
    m["ratio_ci95_half"] = m["ratio_win_over_lin"] * np.sqrt(rel_win ** 2 + rel_lin ** 2)
    m.to_csv(cdir / "cross_os_summary.csv", index=False)

    # Plot 1: Keygen/Sign/Verify/Encaps/Decaps cross-OS ratio (msg_bytes == 0 or 1024)
    core = m[m["algo"].isin(ALL_ALGOS) & m["msg_bytes"].isin([0, 1024])].copy()
    if not core.empty:
        core["label"] = core.apply(
            lambda r: f"{ALGO_LABELS.get(r['algo'], r['algo'])} {r['op']}"
            + (f" ({SIZE_LABELS.get(r['msg_bytes'], r['msg_bytes'])})" if r["msg_bytes"] > 0 else ""),
            axis=1,
        )
        fig, ax = plt.subplots(figsize=(10.5, max(4.5, 0.42 * len(core))))
        y = np.arange(len(core))
        ax.barh(y, core["ratio_win_over_lin"], xerr=core["ratio_ci95_half"], capsize=3)
        ax.axvline(1.0, color="red", linestyle="--", linewidth=1.1, label="Parity (1.0x)")
        ax.set_yticks(y)
        ax.set_yticklabels(core["label"], fontsize=8.5)
        ax.set_xlabel("Latency Ratio (Windows / Ubuntu Linux, 95% propagated CI)")
        ax.set_title("Cross-OS PQC Latency Ratio (>1.0 = Ubuntu faster)", fontweight="bold")
        ax.legend()
        fig.tight_layout()
        fig.savefig(cdir / "compare_latency_ratio.png")
        plt.close(fig)

    # Plot 2: ML-KEM + ML-DSA-44 1KiB ops/s Windows vs Ubuntu
    ops_sub = core[core["op"].isin(["sign", "verify", "encaps", "decaps"])].copy()
    if not ops_sub.empty:
        ops_sub["label"] = ops_sub.apply(lambda r: f"{ALGO_LABELS.get(r['algo'], r['algo'])}\n{r['op']}", axis=1)
        x = np.arange(len(ops_sub))
        w = 0.36
        fig, ax = plt.subplots(figsize=(11, 4.8))
        ax.bar(x - w / 2, ops_sub["throughput_ops_s_win"], w, yerr=ops_sub["throughput_ops_s_ci95_win"], capsize=3, label="Windows")
        ax.bar(x + w / 2, ops_sub["throughput_ops_s_lin"], w, yerr=ops_sub["throughput_ops_s_ci95_lin"], capsize=3, label="Ubuntu Linux")
        ax.set_xticks(x)
        ax.set_xticklabels(ops_sub["label"], fontsize=8.5)
        ax.set_ylabel("Throughput (ops/s, 95% Student-t CI)")
        ax.set_title("Cross-OS PQC Throughput Comparison (Windows vs Ubuntu Linux)", fontweight="bold")
        ax.legend()
        fig.tight_layout()
        fig.savefig(cdir / "compare_throughput_ops.png")
        plt.close(fig)


def main():
    ap = argparse.ArgumentParser(description="Lab 6 Benchmark Summary & 95% Student-t CI Plotter")
    ap.add_argument("--root", default="Output", help="Output root directory (default: Output)")
    args = ap.parse_args()

    out_root = Path(args.root)
    loaded = {}
    for os_tag in ("windows", "ubuntu"):
        os_dir = out_root / os_tag
        bdir = os_dir / "benchmarks"
        if not bdir.exists():
            continue
        df_c, df_t, df_sd, sz = load_os_benchmarks(bdir, os_tag)
        if df_c.empty:
            continue
        export_os_tables(os_dir, os_tag, df_c, df_t, df_sd, sz)
        plot_os(os_dir, os_tag, df_c, df_t, df_sd, sz)
        loaded[os_tag] = df_c
        print(f"[{os_tag}] exported tables & plots under {os_dir}")

    if "windows" in loaded and "ubuntu" in loaded:
        compare_os(out_root, loaded["windows"], loaded["ubuntu"])
        print(f"[compare] exported cross-OS comparison under {out_root / 'compare'}")


if __name__ == "__main__":
    main()
