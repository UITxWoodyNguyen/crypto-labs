#!/usr/bin/env python3
"""Lab 3 benchmark plotting & cross-OS comparison (95% Student-t CI error bars on ALL plots).

Reads Output/<os>/csv/bench_<os>_<compiler>.csv, generates the 4 single-OS plots
(rsa_latency_3072_vs_4096.png, hybrid_latency_vs_size.png, throughput_vs_size.png,
hybrid_overhead_ratio.png) and 3 cross-OS plots (cross_os_rsa_latency.png,
cross_os_throughput.png, cross_os_latency_ratio.png) with explicit 95% CI error bars,
updates hybrid_overhead.csv / cross_os_comparison.csv / cross_os_summary.csv,
and optionally syncs PNGs to --sync-docs-images (e.g. ../docs/image/lab3).
"""
import argparse
import os
import re
import shutil
from pathlib import Path
import numpy as np
import pandas as pd
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

SIZE_LABEL = {1024: "1 KiB", 1048576: "1 MiB", 104857600: "100 MiB"}
PAT = re.compile(r"bench_(windows|ubuntu)_(\w+)")


def size_lbl(n: int) -> str:
    n = int(n)
    if not n:
        return "-"
    if n in SIZE_LABEL:
        return SIZE_LABEL[n]
    if n >= (1 << 20) and n % (1 << 20) == 0:
        return f"{n >> 20} MiB"
    if n >= 1024 and n % 1024 == 0:
        return f"{n >> 10} KiB"
    return f"{n} B"


def yerr_from_ci(d: pd.DataFrame) -> list[np.ndarray]:
    lo = np.clip(d["mean"].to_numpy(dtype=float) - d["ci95_lo"].to_numpy(dtype=float), 0.0, None)
    hi = np.clip(d["ci95_hi"].to_numpy(dtype=float) - d["mean"].to_numpy(dtype=float), 0.0, None)
    return [lo, hi]


def ratio_ci_halfwidth(mean_num: float, half_num: float, mean_den: float, half_den: float) -> float:
    if mean_num <= 0 or mean_den <= 0:
        return 0.0
    ratio = mean_num / mean_den
    rel_sq = (half_num / mean_num) ** 2 + (half_den / mean_den) ** 2
    return float(ratio * np.sqrt(rel_sq))


def save_fig(fig: plt.Figure, out_path: Path) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    fig.tight_layout()
    fig.savefig(out_path, dpi=300, bbox_inches="tight")
    plt.close(fig)
    print(f"Wrote {out_path}")


def generate_single_os_plots(df: pd.DataFrame, os_name: str, compiler: str, plots_dir: Path, csv_dir: Path) -> list[Path]:
    df = df.copy()
    df["op"] = df["algo"].str.replace(r"^(RSA-\d+|Hybrid-\d+|AES-256-GCM)\s*", "", regex=True)
    lat = df[df.metric == "latency"].copy()
    thr = df[df.metric == "throughput"].copy()
    title_tag = f"{os_name} / {compiler}"
    created: list[Path] = []

    # 1) RSA keygen / OAEP enc / OAEP dec (3072 vs 4096) with 95% Student-t CI error bars
    rsa = lat[lat.category == "rsa"]
    if not rsa.empty:
        ops = ["keygen", "OAEP enc", "OAEP dec"]
        bits_list = sorted(rsa.bits.unique())
        x = np.arange(len(ops))
        width = 0.78 / max(len(bits_list), 1)
        fig, ax = plt.subplots(figsize=(7.6, 4.8))
        for i, b in enumerate(bits_list):
            d = rsa[rsa.bits == b].set_index("op").reindex(ops)
            ax.bar(
                x + (i - (len(bits_list) - 1) / 2.0) * width,
                d["mean"],
                width * 0.94,
                yerr=yerr_from_ci(d),
                capsize=4,
                error_kw={"elinewidth": 1.2, "ecolor": "#222222"},
                edgecolor="#222222",
                linewidth=0.5,
                label=f"RSA-{b}",
            )
        ax.set_xticks(x)
        ax.set_xticklabels(ops)
        ax.set_yscale("log")
        ax.set_ylabel("Latency (ms/op, log scale)")
        ax.set_title(f"RSA-OAEP Latency (Error Bars = 95% Student-t CI, {title_tag})")
        ax.legend()
        ax.grid(axis="y", alpha=0.35, linestyle="--")
        p = plots_dir / "rsa_latency_3072_vs_4096.png"
        save_fig(fig, p)
        created.append(p)

    # 2) Hybrid / AES-GCM latency vs payload size (95% Student-t CI error bars)
    fig, ax = plt.subplots(figsize=(7.8, 4.8))
    for (cat, bits, op), d in lat[lat.category.isin(["hybrid", "aes"])].groupby(["category", "bits", "op"]):
        d = d.sort_values("size_bytes")
        label = f"AES-256-GCM {op}" if cat == "aes" else f"Hybrid-{bits} {op}"
        ax.errorbar(
            d["size_bytes"], d["mean"], yerr=yerr_from_ci(d),
            marker="o", capsize=3.5, elinewidth=1.2, ls="--" if cat == "aes" else "-", label=label,
        )
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlabel("Payload size (bytes)")
    ax.set_ylabel("Latency (ms/op, log scale)")
    ax.set_title(f"Hybrid vs AES-256-GCM Latency (Error Bars = 95% Student-t CI, {title_tag})")
    ax.legend(fontsize=8)
    ax.grid(alpha=0.35, which="both", linestyle="--")
    p = plots_dir / "hybrid_latency_vs_size.png"
    save_fig(fig, p)
    created.append(p)

    # 3) Throughput vs payload size (95% Student-t CI error bars)
    fig, ax = plt.subplots(figsize=(7.8, 4.8))
    for (cat, bits, op), d in thr[thr.category.isin(["hybrid", "aes"])].groupby(["category", "bits", "op"]):
        d = d.sort_values("size_bytes")
        label = f"AES-256-GCM {op}" if cat == "aes" else f"Hybrid-{bits} {op}"
        ax.errorbar(
            d["size_bytes"], d["mean"], yerr=yerr_from_ci(d),
            marker="o", capsize=3.5, elinewidth=1.2, ls="--" if cat == "aes" else "-", label=label,
        )
    ax.set_xscale("log")
    ax.set_xlabel("Payload size (bytes)")
    ax.set_ylabel("Throughput (MB/s)")
    ax.set_title(f"Throughput vs Payload Size (Error Bars = 95% Student-t CI, {title_tag})")
    ax.legend(fontsize=8)
    ax.grid(alpha=0.35, which="both", linestyle="--")
    p = plots_dir / "throughput_vs_size.png"
    save_fig(fig, p)
    created.append(p)

    # 4) RSA key-wrap overhead ratio (hybrid / AES-GCM) with propagated 95% Student-t CI error bars
    aes_enc = lat[(lat.category == "aes") & (lat.op == "enc")].set_index("size_bytes")
    over_rows = []
    for bits, d in lat[(lat.category == "hybrid") & (lat.op == "enc")].groupby("bits"):
        d = d.sort_values("size_bytes")
        for _, r in d.iterrows():
            sb = int(r.size_bytes)
            if sb not in aes_enc.index:
                continue
            a_row = aes_enc.loc[sb]
            a_mean = float(a_row["mean"])
            h_mean = float(r["mean"])
            a_half = 0.5 * (float(a_row["ci95_hi"]) - float(a_row["ci95_lo"]))
            h_half = 0.5 * (float(r["ci95_hi"]) - float(r["ci95_lo"]))
            ratio = h_mean / a_mean
            half_ci = ratio_ci_halfwidth(h_mean, h_half, a_mean, a_half)
            over_rows.append({
                "bits": int(bits),
                "size_bytes": sb,
                "size": size_lbl(sb),
                "hybrid_ms": h_mean,
                "aes_gcm_ms": a_mean,
                "overhead_ms": h_mean - a_mean,
                "hybrid_over_aes": ratio,
                "ci95_lo": max(0.0, ratio - half_ci),
                "ci95_hi": ratio + half_ci,
                "ci95_halfwidth": half_ci,
            })
    over_df = pd.DataFrame(over_rows)
    over_df.to_csv(csv_dir / "hybrid_overhead.csv", index=False)
    if not over_df.empty:
        fig, ax = plt.subplots(figsize=(7.6, 4.8))
        for bits, d in over_df.groupby("bits"):
            d = d.sort_values("size_bytes")
            ax.errorbar(
                d["size"],
                d["hybrid_over_aes"],
                yerr=d["ci95_halfwidth"],
                marker="o",
                capsize=4,
                elinewidth=1.2,
                label=f"Hybrid-{bits}",
            )
        ax.set_yscale("log")
        ax.set_ylabel("Hybrid latency / AES-GCM latency (log scale)")
        ax.set_xlabel("Payload size")
        ax.set_title(f"RSA Key-Wrap Overhead Ratio (Error Bars = Propagated 95% CI, {title_tag})")
        ax.axhline(1.0, color="gray", lw=0.9, ls=":")
        ax.legend()
        ax.grid(alpha=0.35, which="both", linestyle="--")
        p = plots_dir / "hybrid_overhead_ratio.png"
        save_fig(fig, p)
        created.append(p)

    return created


def generate_cross_os_plots(frames: list[pd.DataFrame], out_win_csv: Path, plot_dirs: list[Path], docs_dir: Path | None) -> None:
    all_df = pd.concat(frames, ignore_index=True)
    configs = sorted(all_df["config"].unique())
    if len(configs) < 2:
        print("Fewer than 2 OS configs found; skipping cross-OS plots.")
        return

    all_df["ci95_halfwidth"] = 0.5 * (all_df["ci95_hi"] - all_df["ci95_lo"])
    key = ["category", "algo", "bits", "size_bytes", "metric"]
    piv_mean = all_df.pivot_table(index=key, columns="config", values="mean", aggfunc="mean")
    piv_half = all_df.pivot_table(index=key, columns="config", values="ci95_halfwidth", aggfunc="mean")
    piv = piv_mean.reset_index()
    piv.columns.name = None

    base = next((c for c in configs if c.startswith("ubuntu")), configs[0])
    others = [c for c in configs if c != base]
    for c in others:
        piv[f"{c}/{base}"] = piv[c] / piv[base]
    piv["size"] = piv["size_bytes"].map(size_lbl)
    out_win_csv.mkdir(parents=True, exist_ok=True)
    piv.to_csv(out_win_csv / "cross_os_comparison.csv", index=False)

    summ_rows = []
    for c in others:
        col = f"{c}/{base}"
        for (cat, metric), g in piv.groupby(["category", "metric"]):
            r = g[col].replace([np.inf, -np.inf], np.nan).dropna()
            r = r[r > 0]
            if len(r):
                summ_rows.append({
                    "config": c, "baseline": base, "category": cat, "metric": metric,
                    "n_cases": len(r), "geo_mean_ratio": float(np.exp(np.log(r).mean())),
                    "min_ratio": float(r.min()), "max_ratio": float(r.max()),
                })
    pd.DataFrame(summ_rows).to_csv(out_win_csv / "cross_os_summary.csv", index=False)

    # Helper to look up halfwidth aligned to pivot index
    def half_for(df_sub: pd.DataFrame, cfg: str) -> np.ndarray:
        idx = pd.MultiIndex.from_frame(df_sub[key])
        return piv_half.reindex(idx)[cfg].fillna(0.0).to_numpy(dtype=float)

    cross_figs: list[tuple[str, plt.Figure]] = []

    # 5) Cross-OS RSA latency (95% Student-t CI error bars)
    sel = piv[(piv.metric == "latency") & (piv.category == "rsa")].sort_values(["bits", "algo"]).reset_index(drop=True)
    if not sel.empty:
        fig, ax = plt.subplots(figsize=(10.5, 4.8))
        x = np.arange(len(sel))
        w = 0.78 / len(configs)
        for i, c in enumerate(configs):
            ax.bar(
                x + (i - (len(configs) - 1) / 2.0) * w,
                sel[c],
                w * 0.94,
                yerr=half_for(sel, c),
                capsize=3.5,
                error_kw={"elinewidth": 1.1, "ecolor": "#222222"},
                edgecolor="#222222",
                linewidth=0.5,
                label=c,
            )
        ax.set_xticks(x)
        ax.set_xticklabels(sel["algo"], rotation=25, ha="right")
        ax.set_yscale("log")
        ax.set_ylabel("Mean latency (ms/op, log scale)")
        ax.set_title("RSA Latency Across OS / Compiler (Error Bars = 95% Student-t CI)")
        ax.legend()
        ax.grid(axis="y", alpha=0.35, linestyle="--")
        cross_figs.append(("cross_os_rsa_latency.png", fig))

    # 6) Cross-OS AES-GCM / Hybrid throughput (95% Student-t CI error bars)
    t = piv[(piv.metric == "throughput") & (piv.category.isin(["hybrid", "aes"]))] \
        .sort_values(["category", "algo", "size_bytes"]).reset_index(drop=True)
    if not t.empty:
        names = t["algo"] + " @" + t["size_bytes"].map(size_lbl)
        fig, ax = plt.subplots(figsize=(12.6, 5.2))
        x = np.arange(len(t))
        w = 0.78 / len(configs)
        for i, c in enumerate(configs):
            ax.bar(
                x + (i - (len(configs) - 1) / 2.0) * w,
                t[c],
                w * 0.94,
                yerr=half_for(t, c),
                capsize=2.5,
                error_kw={"elinewidth": 1.0, "ecolor": "#222222"},
                edgecolor="#222222",
                linewidth=0.45,
                label=c,
            )
        ax.set_xticks(x)
        ax.set_xticklabels(names, rotation=55, ha="right", fontsize=7.5)
        ax.set_ylabel("Throughput (MB/s)")
        ax.set_title("AES-GCM / Hybrid Throughput Across OS / Compiler (Error Bars = 95% Student-t CI)")
        ax.legend()
        ax.grid(axis="y", alpha=0.35, linestyle="--")
        cross_figs.append(("cross_os_throughput.png", fig))

    # 7) Cross-OS latency ratio with propagated 95% CI error bars
    lat_r = piv[piv.metric == "latency"].copy()
    lat_r["name"] = lat_r["algo"] + lat_r["size_bytes"].map(lambda n: "" if not n else f" @{size_lbl(n)}")
    lat_r = lat_r.sort_values(["category", "algo", "size_bytes"]).reset_index(drop=True)
    if not lat_r.empty and others:
        fig, ax = plt.subplots(figsize=(12.6, 5.2))
        x = np.arange(len(lat_r))
        w2 = 0.76 / len(others)
        base_means = lat_r[base].to_numpy(dtype=float)
        base_halfs = half_for(lat_r, base)
        for i, c in enumerate(others):
            c_means = lat_r[c].to_numpy(dtype=float)
            c_halfs = half_for(lat_r, c)
            ratios = lat_r[f"{c}/{base}"].to_numpy(dtype=float)
            ratio_errs = np.array([
                ratio_ci_halfwidth(cm, ch, bm, bh)
                for cm, ch, bm, bh in zip(c_means, c_halfs, base_means, base_halfs)
            ])
            ax.bar(
                x + (i - (len(others) - 1) / 2.0) * w2,
                ratios,
                w2 * 0.94,
                yerr=ratio_errs,
                capsize=2.5,
                error_kw={"elinewidth": 1.0, "ecolor": "#222222"},
                edgecolor="#222222",
                linewidth=0.45,
                label=f"{c} / {base}",
            )
        ax.axhline(1.0, color="gray", lw=0.9, ls="--")
        ax.set_xticks(x)
        ax.set_xticklabels(lat_r["name"], rotation=55, ha="right", fontsize=7.5)
        ax.set_ylabel(f"Latency ratio vs {base}")
        ax.set_title(f"Cross-OS Latency Ratio vs {base} (>1 = slower, Error Bars = Propagated 95% CI)")
        ax.legend()
        ax.grid(axis="y", alpha=0.35, linestyle="--")
        cross_figs.append(("cross_os_latency_ratio.png", fig))

    for fname, fig in cross_figs:
        # Save into first plot_dir, then copy to any secondary plot_dirs & docs_dir
        primary = plot_dirs[0] / fname
        save_fig(fig, primary)
        for extra_dir in plot_dirs[1:]:
            extra_dir.mkdir(parents=True, exist_ok=True)
            shutil.copy2(primary, extra_dir / fname)
            print(f"Copied {extra_dir / fname}")
        if docs_dir is not None:
            docs_dir.mkdir(parents=True, exist_ok=True)
            shutil.copy2(primary, docs_dir / fname)
            print(f"Synced {docs_dir / fname}")


def main() -> int:
    script_dir = Path(__file__).resolve().parent
    default_root = script_dir.parent / "Output"

    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--root", default=str(default_root), help="Lab 3 Output directory")
    ap.add_argument("--sync-docs-images", help="Optional directory (e.g. ../docs/image/lab3) to copy PNGs into")
    args = ap.parse_args()

    out_root = Path(args.root).resolve()
    docs_dir = Path(args.sync_docs_images).resolve() if args.sync_docs_images else None

    frames = []
    single_plot_dirs = []
    for f in sorted(out_root.glob("*/csv/bench_*.csv")):
        m = PAT.fullmatch(f.stem)
        if not m:
            continue
        plat, comp = m.groups()
        d = pd.read_csv(f)
        plots_dir = out_root / plat / "plots"
        csv_dir = out_root / plat / "csv"
        created = generate_single_os_plots(d, plat, comp, plots_dir, csv_dir)
        single_plot_dirs.append(plots_dir)
        if docs_dir is not None and plat == "windows":
            docs_dir.mkdir(parents=True, exist_ok=True)
            for p in created:
                shutil.copy2(p, docs_dir / p.name)
                print(f"Synced {docs_dir / p.name}")
        d["config"] = f"{plat}-{comp}"
        frames.append(d)

    if not frames:
        raise SystemExit(f"No bench_<os>_<compiler>.csv files found under {out_root}")

    if single_plot_dirs:
        generate_cross_os_plots(frames, out_root / "windows" / "csv", [out_root / "windows" / "plots"], docs_dir)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
