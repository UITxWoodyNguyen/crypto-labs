#!/usr/bin/env bash
set -euo pipefail

LAB_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$LAB_DIR"
OUT_DIR="${OUT_DIR:-$LAB_DIR/Output/ubuntu/bench_v2}"
mkdir -p "$OUT_DIR"

if [[ -n "${AESTOOL:-}" ]]; then
    TOOL="$AESTOOL"
else
    TOOL="$LAB_DIR/build_ubuntu_gcc/aestool"
fi
if [[ ! -x "$TOOL" ]]; then
    echo "[ERROR] aestool executable not found: $TOOL" >&2
    echo "        Set AESTOOL or build with scripts/build_linux.sh first." >&2
    exit 1
fi

LOG_FILE="$OUT_DIR/bench_ubuntu.log"
: > "$LOG_FILE"

run_bench() {
    local size="$1"
    local runs="$2"
    local ops="$3"
    local output="$OUT_DIR/bench_ubuntu_${size}.csv"
    echo "[INFO] ${size}: ${runs} runs, ${ops} ops/run, warmup 1.5s -> ${output}" | tee -a "$LOG_FILE"
    "$TOOL" bench --sizes "$size" --runs "$runs" --ops "$ops" --warmup 1.5 --csv "$output" | tee -a "$LOG_FILE"
}

# Unified protocol (v2): runs in [30, 100], backend-independent fixed ops/run (~16 MiB/run capped [1, 1000]).
# Baseline v1 CSVs remain preserved in Output/ubuntu/bench/.
run_bench 1MiB 30 1000
run_bench 100MiB 30 1000
run_bench 1GiB 30 1000
