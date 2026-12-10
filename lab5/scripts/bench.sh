#!/usr/bin/env bash
# bench.sh - Run standardized Lab 5 benchmark suite on Ubuntu Linux
# Usage (from lab5/):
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

SIGTOOL="$BIN_DIR/sigtool"
SIGBENCH="$BIN_DIR/sigbench"
[[ -x "$SIGBENCH" ]] || { echo "ERROR: $SIGBENCH not found. Run scripts/build_linux.sh $COMPILER first." >&2; exit 1; }

RUNS="${RUNS:-30}"
KEYGEN_RUNS="${KEYGEN_RUNS:-30}"
WARMUP="${WARMUP:-1.5}"
BLOCK_OPS="${BLOCK_OPS:-1000}"
MAX_BLOCK_BYTES="${MAX_BLOCK_BYTES:-67108864}"
SEED="${SEED:-0x9e3779b97f4a7c15}"
TIMING_ITERS="${TIMING_ITERS:-2000}"

OS_DIR="${OS_DIR:-Output/ubuntu}"
mkdir -p "$OS_DIR"/{benchmarks,logs,tables,plots,kat}

echo "=== [1/4] Recording hardware/OS/compiler metadata ==="
"$SIGBENCH" info | tee "$OS_DIR/logs/hardware.json"

echo
echo "=== [2/4] Running KAT verification ==="
if [[ -x "$SIGTOOL" ]]; then
  "$SIGTOOL" --kat kat/vectors.json | tee "$OS_DIR/kat/kat_results.txt" | tail -n 3
fi

echo
echo "=== [3/4] Running sigbench core suite (N=$RUNS, warmup=${WARMUP}s, block_ops=$BLOCK_OPS, seed=$SEED) ==="
for algo in ecdsa-p256 ecdsa-p384 rsa-pss-3072; do
  echo "--- Benchmarking $algo ---"
  "$SIGBENCH" run --algos "$algo" --hashes sha256,sha384 \
    --sizes 1024,16384,1048576,8388608 \
    --runs "$RUNS" --keygen-runs "$KEYGEN_RUNS" \
    --warmup-sec "$WARMUP" --block-ops "$BLOCK_OPS" \
    --max-block-bytes "$MAX_BLOCK_BYTES" --seed "$SEED" \
    --out "$OS_DIR/benchmarks/ubuntu_${algo}.json"
done

echo
echo "=== [4/4] Running Bonus B timing-variance benchmarks (iters=$TIMING_ITERS) ==="
"$SIGBENCH" timing --algo ecdsa-p256 --hashes sha256 --iters "$TIMING_ITERS" --warmup-sec 1.0 --seed "$SEED" --out "$OS_DIR/benchmarks/ubuntu_timing_ecdsa-p256.json"
"$SIGBENCH" timing --algo rsa-pss-3072 --hashes sha256 --iters "$TIMING_ITERS" --warmup-sec 1.0 --seed "$SEED" --out "$OS_DIR/benchmarks/ubuntu_timing_rsa-pss-3072.json"

echo
echo "SUCCESS! Raw Ubuntu benchmark JSONs saved under $OS_DIR/benchmarks/"
echo "Next step: python3 scripts/plot_bench.py"
