#!/usr/bin/env bash
# Benchmark theo protocol đồng bộ N=100 của Lab 3. Kết quả -> Output/ubuntu/{csv,logs}
# Dùng: scripts/bench.sh [build_dir]   (mặc định: build_ubuntu_gcc)
# Biến môi trường tùy chọn:
#   RUNS=100 KEYGEN_RUNS=100 RSA_BLOCK=100 HYBRID_BLOCK=0 WARMUP=1.0 KEYGEN_WARMUP=1.0
set -euo pipefail
cd "$(dirname "$0")/.."
DIR="${1:-build_ubuntu_gcc}"
BIN="$DIR/rsatool"
[ -x "$BIN" ] || { echo "Không thấy $BIN - hãy build trước (scripts/build_linux.sh)"; exit 1; }
COMPILER="${DIR##*_}"

RUNS="${RUNS:-100}"
KEYGEN_RUNS="${KEYGEN_RUNS:-100}"
RSA_BLOCK="${RSA_BLOCK:-100}"
HYBRID_BLOCK="${HYBRID_BLOCK:-0}"
WARMUP="${WARMUP:-1.0}"
KEYGEN_WARMUP="${KEYGEN_WARMUP:-1.0}"

STORAGE_INFO=$(lsblk -dn -o NAME,ROTA,TRAN,MODEL 2>/dev/null | grep -Ev '^(loop|ram|zram)' | awk '{r=($2=="0"?"SSD":"HDD"); t=($3==""?"local":$3); printf "%s(%s/%s); ", $1, t, r}' | sed 's/; $//' || true)
[ -n "$STORAGE_INFO" ] || STORAGE_INFO="unknown"
GOV_INFO=$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null || echo "n/a (set: sudo cpupower frequency-set -g performance)")

mkdir -p Output/ubuntu/csv Output/ubuntu/logs
"$BIN" bench --what all --bits both \
  --runs "$RUNS" --keygen-runs "$KEYGEN_RUNS" --rsa-block "$RSA_BLOCK" --hybrid-block "$HYBRID_BLOCK" \
  --warmup "$WARMUP" --keygen-warmup "$KEYGEN_WARMUP" \
  --storage "$STORAGE_INFO" --power-plan "$GOV_INFO" \
  --hw-json "Output/ubuntu/csv/hardware.json" \
  --csv "Output/ubuntu/csv/bench_ubuntu_${COMPILER}.csv" | tee Output/ubuntu/logs/bench.log
