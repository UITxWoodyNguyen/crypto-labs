#!/usr/bin/env bash
# Lab 4 - automated tests, negative tests, attack demos and benchmark (Ubuntu).
# Run from the lab4/ directory after building:  ./scripts/run_tests_and_bench.sh
#
# Environment knobs:
#   RUNS=30        independent timed runs per case (lab requires N >= 30)
#   WARMUP=2       warm-up seconds per case (lab: 1-2 s)
#   DATA_SEED=0x9e3779b97f4a7c15   fixed PRNG seed for synthetic benchmark payloads (NEVER keys)
#   OPS_PER_BLOCK= (empty => adaptive ~128 MiB/block: 128 for 1MB, 1 for 100MB/1GB)
#   QUICK=1        skip the 1 GiB files (smoke test only; NOT valid for the report)
#   MD5_FASTCOLL=/path/to/md5_fastcoll   enable the MD5 collision demo
#   BUILD_DIR=build_ubuntu_gcc   OS_DIR=Output/ubuntu
set -uo pipefail
cd "$(dirname "$0")/.."

OS_DIR="${OS_DIR:-Output/ubuntu}"
BUILD_DIR="${BUILD_DIR:-build_ubuntu_gcc}"
BIN="$BUILD_DIR/hashtool"
TEST_BIN="$BUILD_DIR/lab4_tests"
LE_BIN="$BUILD_DIR/length_extension_demo"
RUNS="${RUNS:-30}"
WARMUP="${WARMUP:-2}"
DATA_SEED="${DATA_SEED:-0x9e3779b97f4a7c15}"
OPS_PER_BLOCK="${OPS_PER_BLOCK:-}"
FAILS=0

[[ -x "$BIN" ]] || { echo "ERROR: $BIN not found - build first (see README)"; exit 2; }
[[ -x "$TEST_BIN" ]] || { echo "ERROR: $TEST_BIN not found - configure with BUILD_TESTS=ON and build first"; exit 2; }

echo "=== [1/6] Khoi tao cau truc thu muc $OS_DIR ==="
mkdir -p "$OS_DIR"/{test_results,benchmarks,logs} "$OS_DIR"/attacks/{md5_collision,length_extension}

echo "=== [2/6] Thong tin phan cung/OS (bang Hardware cho bao cao) ==="
{
  echo "date_utc: $(date -u +%FT%TZ)"
  echo "kernel: $(uname -srvm)"
  grep -m1 PRETTY_NAME /etc/os-release 2>/dev/null || true
  lscpu 2>/dev/null | grep -E "Model name|^CPU\(s\)|Thread|Core|Socket|MHz|L1d|L2|L3" || true
  echo "sha_ni/avx2/aes flags: $(grep -m1 -o -w -E 'sha_ni|avx2|aes|avx512f' /proc/cpuinfo | sort -u | tr '\n' ' ')"
  free -h 2>/dev/null | head -2
  echo "cpu governor: $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null || echo 'n/a (set to performance for the report: sudo cpupower frequency-set -g performance)')"
  echo "openssl: $(openssl version 2>/dev/null)"
  echo "compiler: $(g++ --version 2>/dev/null | head -1)"
  echo "build type: $(grep -m1 CMAKE_BUILD_TYPE "$BUILD_DIR/CMakeCache.txt" 2>/dev/null)"
  echo "storage: $(lsblk -d -o NAME,ROTA,TYPE 2>/dev/null | tr '\n' ';')  (ROTA=0 => SSD)"
} | tee "$OS_DIR/logs/hardware.txt"

echo "=== [3/6] Unit tests & NIST KATs ==="
"$TEST_BIN" > "$OS_DIR/logs/unit_tests.log" 2>&1
TEST_RC=$?
tail -3 "$OS_DIR/logs/unit_tests.log"
[[ $TEST_RC -eq 0 ]] || { echo "Unit tests FAILED"; FAILS=$((FAILS+1)); }
"$BIN" --kat tests/vectors/nist_hash_vectors.json | tee "$OS_DIR/test_results/kat_results.txt" | tail -2
[[ ${PIPESTATUS[0]} -eq 0 ]] || { echo "KAT FAILED"; FAILS=$((FAILS+1)); }

echo "=== [4/6] Negative tests (fail-closed: every case MUST exit non-zero) ==="
NEG="$OS_DIR/test_results/negative_tests.log"; : > "$NEG"
neg() {  # neg "<description>" args...
  local desc="$1"; shift
  local out rc
  out=$("$BIN" "$@" 2>&1 >/dev/null); rc=$?
  if [[ $rc -ne 0 ]]; then echo "PASS [exit=$rc] $desc :: ${out%%$'\n'*}" | tee -a "$NEG"
  else echo "FAIL [exit=0 - was ACCEPTED] $desc" | tee -a "$NEG"; FAILS=$((FAILS+1)); fi
}
V=tests/vectors/nist_hash_vectors.json
neg "unsupported algorithm md4"            hash --algo md4 --in "$V"
neg "legacy md5 without --allow-legacy"    hash --algo md5 --in "$V"
neg "uppercase identifier SHA256"          hash --algo SHA256 --in "$V"
neg "SHAKE without --outlen"               hash --algo shake256 --in "$V"
neg "fixed-size hash with --outlen"        hash --algo sha256 --in "$V" --outlen 8
neg "SHAKE outlen above 1 MiB cap"         hash --algo shake128 --in "$V" --outlen 99999999
neg "non-numeric --outlen"                 hash --algo shake128 --in "$V" --outlen abc
neg "missing input file"                   hash --algo sha256 --in non_existent_file.bin
neg "directory as input"                   hash --algo sha256 --in tests
neg "no input given"                       hash --algo sha256
neg "both --in and --text"                 hash --algo sha256 --in "$V" --text x
neg "unknown option"                       hash --algo sha256 --in "$V" --turbo
neg "bad --encode"                         hash --algo sha256 --in "$V" --encode rot13
neg "--stream and --mmap together"         hash --algo sha256 --in "$V" --stream --mmap
neg "unknown command"                      frobnicate
neg "KAT file missing"                     --kat no_such_vectors.json
TMPD=$(mktemp -d); trap 'rm -rf "$TMPD"' EXIT
neg "gen-data zero seed rejected"            gen-data --size 1024 --seed 0 --out "$TMPD/zero_seed.bin"
neg "gen-data zero size rejected"            gen-data --size 0 --out "$TMPD/zero_size.bin"
echo '{ broken json' > "$TMPD/bad.json"; neg "KAT file malformed JSON" --kat "$TMPD/bad.json"
echo '{"tests":[{"id":"t","algo":"sha256","msg_text":"abc","expected_hex":"00"}]}' > "$TMPD/wrong.json"; neg "KAT mismatch is a failure" --kat "$TMPD/wrong.json"

echo "--- X.509 / PKI evidence + tampering ---"
if command -v openssl >/dev/null; then
  PKI_OUT=pki_tls/out
  [[ -f "$PKI_OUT/server.crt" ]] || bash pki_tls/gen_local_pki.sh >/dev/null 2>&1
  "$BIN" cert-verify --cert $PKI_OUT/server.crt --issuer $PKI_OUT/ca.crt --out "$OS_DIR/test_results/cert_info.json" >/dev/null 2>"$TMPD/e" \
    && echo "PASS cert verified with issuer :: $(cat "$TMPD/e")" | tee -a "$NEG" || { echo "FAIL leaf+issuer should verify" | tee -a "$NEG"; FAILS=$((FAILS+1)); }
  "$BIN" cert-verify --cert $PKI_OUT/ca.crt >/dev/null 2>"$TMPD/e" \
    && echo "PASS self-signed CA verified :: $(cat "$TMPD/e")" | tee -a "$NEG" || { echo "FAIL CA self-signature" | tee -a "$NEG"; FAILS=$((FAILS+1)); }
  neg "leaf without issuer key (not trusted)"   cert-verify --cert $PKI_OUT/server.crt
  neg "leaf checked against itself as issuer"   cert-verify --cert $PKI_OUT/server.crt --issuer $PKI_OUT/server.crt
  openssl x509 -in $PKI_OUT/server.crt -outform DER -out "$TMPD/s.der"
  # (a) flip one character of the Subject CN inside TBS: still parses, signature must fail
  cp "$TMPD/s.der" "$TMPD/t.der"; OFF=$(grep -obUa "localhost" "$TMPD/t.der" | head -1 | cut -d: -f1)
  printf 'm' | dd of="$TMPD/t.der" bs=1 seek="$OFF" conv=notrunc status=none
  neg "tampered TBS (Subject CN localhost->mocalhost)" cert-verify --cert "$TMPD/t.der" --issuer $PKI_OUT/ca.crt
  # (b) flip the last byte (inside the signature value)
  cp "$TMPD/s.der" "$TMPD/u.der"; SZ=$(stat -c%s "$TMPD/u.der"); printf '\x00' | dd of="$TMPD/u.der" bs=1 seek=$((SZ-1)) conv=notrunc status=none
  neg "tampered signature value"                cert-verify --cert "$TMPD/u.der" --issuer $PKI_OUT/ca.crt
  head -c 50 "$TMPD/s.der" > "$TMPD/trunc.der"; neg "truncated certificate" cert-verify --cert "$TMPD/trunc.der"
  echo "garbage" > "$TMPD/g.pem"; neg "garbage file as certificate" cert-verify --cert "$TMPD/g.pem"
  # TLS evidence only if Apache is listening (443, or 8443 from pki_tls/apache_linux_demo.sh)
  TLSPORT=""; for p in 443 8443; do (echo > /dev/tcp/127.0.0.1/$p) 2>/dev/null && { TLSPORT=$p; break; }; done
  if [[ -n "$TLSPORT" ]]; then bash pki_tls/tls_check.sh localhost "$TLSPORT" $PKI_OUT/ca.crt "$OS_DIR/test_results/tls_verification.log" >/dev/null && \
    echo "TLS evidence saved (port $TLSPORT)"; else echo "(no HTTPS server found - run: bash pki_tls/apache_linux_demo.sh start   then re-run this script)"; fi
else echo "openssl CLI not found - X.509 scenarios skipped"; fi

echo "=== [5/6] Practical attacks (offline sandbox, test keys only) ==="
if [[ -x "$LE_BIN" ]]; then
  "$LE_BIN" selftest --out-dir "$OS_DIR/attacks/length_extension" | tee "$OS_DIR/attacks/length_extension/run.log" | tail -4
  [[ ${PIPESTATUS[0]} -eq 0 ]] || FAILS=$((FAILS+1))
fi
if [[ -n "${MD5_FASTCOLL:-}" ]]; then
  python3 attacks/md5_collision/make_md5_collision_demo.py --fastcoll "$MD5_FASTCOLL" \
     --out-dir "$OS_DIR/attacks/md5_collision" --hashtool "$BIN" | tail -12 || FAILS=$((FAILS+1))
else echo "(MD5_FASTCOLL not set - skipping collision demo; see README to build hashclash)"; fi

echo "=== [6/6] Benchmark (N=$RUNS, warm-up ${WARMUP}s, seed=${DATA_SEED}, adaptive ops/block) ==="
DATA_DIR=$(mktemp -d /tmp/lab4_bench_XXXX)
trap 'rm -rf "$TMPD" "$DATA_DIR"' EXIT
SIZES=("1MB:1048576" "100MB:104857600"); [[ "${QUICK:-0}" == "1" ]] || SIZES+=("1GB:1073741824")
for s in "${SIZES[@]}"; do   # deterministic fixed-seed synthetic *data* (never used as keys)
  "$BIN" gen-data --size "${s##*:}" --seed "$DATA_SEED" --out "$DATA_DIR/${s%%:*}.bin" || FAILS=$((FAILS+1))
done
DATA_1MB_SHA256=$("$BIN" hash --algo sha256 --in "$DATA_DIR/1MB.bin" | awk '{print $1}')
{
  echo "bench_data_seed: $DATA_SEED"
  echo "bench_1MB_sha256: $DATA_1MB_SHA256"
  echo "bench_ops_per_block: ${OPS_PER_BLOCK:-adaptive(~128MiB/block)}"
} | tee -a "$OS_DIR/logs/hardware.txt"
OPS_ARG=()
[[ -n "$OPS_PER_BLOCK" ]] && OPS_ARG=(--ops-per-block "$OPS_PER_BLOCK")
CSV="$OS_DIR/benchmarks/benchmark_results.csv"; rm -f "$CSV"
for algo in sha256 sha512 sha3-256 sha3-512; do
  for s in "${SIZES[@]}"; do
    label="${s%%:*}"
    for mode in stream mmap; do
      echo "  $algo | $label | $mode"
      "$BIN" bench --algo "$algo" --in "$DATA_DIR/$label.bin" --io "$mode" --runs "$RUNS" \
        --warmup-sec "$WARMUP" --data-seed "$DATA_SEED" "${OPS_ARG[@]}" \
        --size-label "$label" --os-label ubuntu --csv "$CSV" || FAILS=$((FAILS+1))
    done
  done
done
echo "Rows written: $(($(wc -l < "$CSV") - 1)) -> $CSV"

echo
if [[ $FAILS -eq 0 ]]; then echo "=== ALL CHECKS PASSED. Results in $OS_DIR ==="; else echo "=== $FAILS CHECK(S) FAILED - see logs in $OS_DIR ==="; exit 1; fi
