#!/usr/bin/env bash
# bench.sh - Run standardized Lab 6 benchmark suite on Ubuntu Linux
# Usage (from lab6/):
#     bash scripts/bench.sh [gcc|clang]
# Env overrides:
#     RUNS=30 (30..100)  KEYGEN_RUNS=30  WARMUP=1.5  BLOCK_OPS=1000
#     MAX_BLOCK_BYTES=67108864  SEED=0x9e3779b97f4a7c15  TIMING_ITERS=2000
set -euo pipefail

cd "$(dirname "$0")/.."

COMPILER="${1:-gcc}"
case "$COMPILER" in
  gcc)   BIN_DIR="${BIN_DIR:-build_ubuntu_gcc}" ;;
  clang) BIN_DIR="${BIN_DIR:-build_ubuntu_clang}" ;;
  *) echo "Usage: bash scripts/bench.sh [gcc|clang]" >&2; exit 2 ;;
esac

PQTOOL="$BIN_DIR/pqtool"
PQBENCH="$BIN_DIR/pqbench"
[[ -x "$PQBENCH" ]] || { echo "ERROR: $PQBENCH not found. Run bash scripts/build_linux.sh $COMPILER first." >&2; exit 1; }

RUNS="${RUNS:-30}"
KEYGEN_RUNS="${KEYGEN_RUNS:-30}"
WARMUP="${WARMUP:-1.5}"
BLOCK_OPS="${BLOCK_OPS:-1000}"
MAX_BLOCK_BYTES="${MAX_BLOCK_BYTES:-67108864}"
SEED="${SEED:-0x9e3779b97f4a7c15}"
TIMING_ITERS="${TIMING_ITERS:-2000}"

OS_DIR="${OS_DIR:-Output/ubuntu}"
mkdir -p "$OS_DIR"/{benchmarks,logs,tables,plots,kat}

echo "=== [1/5] Recording hardware/OS/compiler metadata ==="
"$PQBENCH" info | tee "$OS_DIR/logs/hardware.json"

echo
echo "=== [2/5] Running KAT verification ==="
if [[ -x "$PQTOOL" ]]; then
  "$PQTOOL" --kat kat/vectors.json | tee "$OS_DIR/kat/kat_results.txt" | tail -n 3
fi

echo
echo "=== [3/5] Running pqbench core suite (N=$RUNS, warmup=${WARMUP}s, block_ops=$BLOCK_OPS, seed=$SEED) ==="
for algo in mldsa-44 mldsa-65 mldsa-87 mlkem-512 mlkem-768 mlkem-1024; do
  echo "--- Benchmarking $algo ---"
  "$PQBENCH" run --algos "$algo" \
    --sizes 1024,16384,1048576,8388608 \
    --runs "$RUNS" --keygen-runs "$KEYGEN_RUNS" \
    --warmup-sec "$WARMUP" --block-ops "$BLOCK_OPS" \
    --max-block-bytes "$MAX_BLOCK_BYTES" --seed "$SEED" \
    --out "$OS_DIR/benchmarks/ubuntu_${algo}.json"
done

echo
echo "=== [4/5] Running Bonus B timing-variance benchmarks (iters=$TIMING_ITERS) ==="
"$PQBENCH" timing --algo mldsa-44 --iters "$TIMING_ITERS" --warmup-sec 1.0 --seed "$SEED" --out "$OS_DIR/benchmarks/ubuntu_timing_mldsa-44.json"
"$PQBENCH" timing --algo mlkem-512 --iters "$TIMING_ITERS" --warmup-sec 1.0 --seed "$SEED" --out "$OS_DIR/benchmarks/ubuntu_timing_mlkem-512.json"

echo
echo "=== [5/5] Running ML-DSA rejection-sampling distribution study (iters=$TIMING_ITERS) ==="
"$PQBENCH" signdist --algo mldsa-44 --iters "$TIMING_ITERS" --warmup-sec 1.0 --seed "$SEED" --out "$OS_DIR/benchmarks/ubuntu_signdist_mldsa-44.json"

echo
echo "SUCCESS! Raw Ubuntu benchmark JSONs saved under $OS_DIR/benchmarks/"
echo "Next step: python3 scripts/plot_bench.py"
