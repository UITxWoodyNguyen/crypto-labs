# Lab 2 — Pure C++17 AES-128 & CTR Mode (`aestool`)

`aestool` is a standalone C++17 CLI implementing **AES-128 from scratch** (FIPS-197) and **CTR mode** (NIST SP 800-38A) with **no external cryptographic libraries** in the core cipher. **OpenSSL 4.0.2** is used exclusively as an external reference for cross-validation (`xval`) and benchmark comparison.

> **Security notice:** CTR provides confidentiality only — never integrity or authenticity. Never reuse a `(key, IV)` pair. Do not use Lab 2 directly in production without an authentication layer (e.g., AES-GCM or Encrypt-then-MAC).

See the [root README](../README.md) for the repository map and the master report ([`docs/report.tex`](../docs/report.tex), [`docs/NT219_Report.pdf`](../docs/NT219_Report.pdf)) for full security analysis and cross-OS plots.

---

## Objective & Design

- **AES-128 core (FIPS-197):** 128-bit key, 128-bit block, 10 rounds (`AddRoundKey`, `SubBytes`, `ShiftRows`, `MixColumns`, `KeyExpansion`, and inverse cipher).
- **Three S-box backends** for performance/memory/side-channel comparison:

| Backend | Table Size | Notes |
|---|---|---|
| `table` (default) | 256 B S-box + 256 B inverse | Byte-oriented, readable FIPS-197 reference; secret-indexed lookups |
| `ttable` | 4 KiB (4 × 1 KiB tables) | Fastest pure C++ backend; classic cache-timing target (Prime+Probe) |
| `computed` | 0 B lookup tables | Algebraic `S(x) = affine(x^254)` in GF(2^8); eliminates S-box table indexing at high CPU cost |

- **CTR specification (NIST SP 800-38A):**
  - 16-byte IV (`12 B nonce || 4 B zero counter` when auto-generated with the OS CSPRNG).
  - Full 128-bit **big-endian** counter (byte 15 increments first); arbitrary-length plaintext with no padding.
  - **No wrap-around:** counter overflow past `FF..FF` fails closed with exit code `5`.
  - When `--iv` is omitted on `encrypt`, the IV is written to `<output>.iv` and automatically read by `decrypt`.
- **Fail-closed I/O:** rejects wrong key/IV lengths, missing files, invalid KAT JSON, unsupported modes, and existing output files unless `--force` is specified.

---

## Project Layout

```text
lab2/
├── CMakeLists.txt
├── README.md
├── src/                  # aes128, aes_tables, ctr, errors, json, kat, xval, bench, stats, util, main
├── tests/                # test_aes.cpp (Catch2) and cli_e2e.cmake
├── kat/vectors.json      # FIPS-197, AESAVS, and NIST SP 800-38A vectors (21 cases)
├── scripts/              # build_{linux.sh,windows.bat}, bench.{sh,bat}, demo.sh, plot_bench.py, compare.py
├── gui/aestool_gui.py    # Optional Python GUI
├── release/              # Prebuilt Windows (aestool_msvc.exe) & Ubuntu (aestool_gcc) binaries
└── Output/               # Saved v1 baseline (bench/, compare/) and v2 (bench_v2/, compare_v2/) evidence
```

---

## Dependencies & Versions

| Component | Version | Notes |
|---|---|---|
| CMake | `>= 3.20` | Out-of-source builds (`build_<os>_<compiler>/`) |
| C++ compiler | C++17 | MSVC (`/MT`), MinGW-w64 GCC, MSYS2 Clang, Ubuntu GCC/Clang |
| OpenSSL | `4.0.2` (`>= 1.1`) | Reference only (`xval` & benchmark baseline): `D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}` (Win) or `~/Desktop/nt219lib/openssl/{gcc,clang}` (Ubuntu) |
| Catch2 | `v3` | Local or auto-fetched (`v3.5.3`) via `FetchContent` |
| Python 3 | `>= 3.9` (optional) | `numpy`, `pandas`, `matplotlib` for `plot_bench.py` and `compare.py` |

### Ubuntu Dependency Setup

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake g++ clang git libssl-dev pkg-config catch2 python3 python3-numpy python3-pandas python3-matplotlib
```

---

## Build & Test

Run all commands from `lab2/`.

### Windows 10

Run from Command Prompt (use an **x64 Visual Studio Developer Command Prompt** for MSVC):

```bat
scripts\build_windows.bat msvc
scripts\build_windows.bat gcc
scripts\build_windows.bat clang
```

Manual CMake (MSVC):

```bat
cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_msvc --config Release --parallel
ctest --test-dir build_windows_msvc -C Release --output-on-failure
```

*(Note: CMake skips runtime unit tests on Windows Clang due to prebuilt dependency ABI mismatch; use MSVC or MinGW-w64 GCC for runtime evidence.)*

### Ubuntu 26.04.1 LTS

```bash
bash scripts/build_linux.sh gcc
bash scripts/build_linux.sh clang
```

Manual CMake (GCC):

```bash
cmake -S . -B build_ubuntu_gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_gcc --parallel
ctest --test-dir build_ubuntu_gcc --output-on-failure
```

Expected CTest suites: `unit_tests` (`24/24` Catch2), `kat_runner` (`21/21` vectors), and `cli_end_to_end`.

Prebuilt binaries are included at `release/windows/aestool_msvc.exe` and `release/ubuntu/aestool_gcc`.

---

## CLI Reference & Examples

Replace `aestool` with `build_windows_msvc\Release\aestool.exe` or `./build_ubuntu_gcc/aestool`.

| Command | Purpose |
|---|---|
| `keygen` | Generate 16-byte AES-128 key via OS CSPRNG |
| `ivgen` | Generate 16-byte IV (12 B nonce + 4 B zero counter) |
| `encrypt` / `decrypt` | AES-128-CTR transform (sidecar `.iv` when `--iv` omitted) |
| `--kat FILE` | Run NIST/FIPS KAT suite (exits `6` on failure) |
| `xval` | Cross-validate against OpenSSL (`--ref openssl --cases 200`) |
| `bench` | Standardized benchmark runner exporting CSV with 95% CI stats |

Exit codes: `0` OK · `1` internal error · `2` usage · `3` invalid input · `4` I/O or overwrite refusal · `5` counter overflow · `6` KAT/xval failure.

```bash
# Quick round-trip using auto-generated sidecar IV (<output>.iv)
aestool keygen --out work/key.bin
aestool encrypt --mode ctr --key work/key.bin --in work/msg.bin --out work/ct.bin
aestool decrypt --mode ctr --key work/key.bin --in work/ct.bin --out work/dec.bin

# Select S-box backend explicitly
aestool encrypt --mode ctr --sbox ttable --key work/key.bin --in work/msg.bin --out work/ct_tt.bin

# KAT and OpenSSL cross-validation
aestool --kat kat/vectors.json --verbose
aestool xval --ref openssl --cases 200

# Negative tests (expected failures)
aestool encrypt --key-hex 0011 --text "bad key"                       # exit 3
aestool encrypt --key work/key.bin --iv-hex ffffffffffffffffffffffffffffffff --text "counter overflow"  # exit 5
```

Avoid `--key-hex` for real secrets (exposed in shell history/process list); prefer `--key FILE`.

---

## Standardized Benchmark Protocol (v2)

The v2 protocol replaces v1 throughput-dependent auto-calibration with deterministic payload-based `ops/run` (`~16 MiB/run`, clamped to `[1, 1000]`) and outputs to `Output/<os>/bench_v2/` so v1 baseline CSVs under `Output/<os>/bench/` and `Output/compare/` remain untouched.

| Payload Size | `--runs` | `--ops` | `--warmup` | Output File |
|---|---:|---:|---:|---|
| `1 MiB` | `100` | `16` | `1.5 s` | `bench_<os>_1MiB.csv` |
| `100 MiB` | `100` | `1` | `1.5 s` | `bench_<os>_100MiB.csv` |
| `1 GiB` | `30` | `1` | `1.5 s` | `bench_<os>_1GiB.csv` |

1. Pin power mode before benchmarking:
   - Windows: `powercfg /setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c` (High performance)
   - Ubuntu: `echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor`
2. Run the platform script:
   - Windows: `scripts\bench.bat`
   - Ubuntu: `bash scripts/bench.sh`
3. Generate single-OS and cross-OS 95% Student-t CI plots:

```bash
python3 scripts/plot_bench.py \
  Output/ubuntu/bench_v2/bench_ubuntu_1MiB.csv \
  Output/ubuntu/bench_v2/bench_ubuntu_100MiB.csv \
  Output/ubuntu/bench_v2/bench_ubuntu_1GiB.csv \
  --out-prefix Output/ubuntu/bench_v2/plot_ubuntu

python3 scripts/compare.py \
  Output/ubuntu/bench_v2/bench_ubuntu_1MiB.csv \
  Output/ubuntu/bench_v2/bench_ubuntu_100MiB.csv \
  Output/ubuntu/bench_v2/bench_ubuntu_1GiB.csv \
  Output/windows/bench_v2/bench_windows_1MiB.csv \
  Output/windows/bench_v2/bench_windows_100MiB.csv \
  Output/windows/bench_v2/bench_windows_1GiB.csv \
  --out-dir Output/compare_v2
```

*(Note: `computed` backend is ~1 MB/s; benchmark it separately on smaller payloads such as `64KiB,1MiB`.)*

---

## Known Limitations

- Implements **AES-128** and **CTR** only (bonus AES-192/256, XTS, and AES-NI/bit-sliced implementations are not included).
- `table` and `ttable` intentionally perform secret-indexed memory lookups for cache-timing analysis; `computed` removes S-box table indexing but is not formally proven constant-time end-to-end.
- No persistent cross-process nonce database is maintained; manual `--iv` reuse emits a warning only.
- Windows Clang skips runtime CTest execution due to dependency ABI mismatch.
- `compare.py` expects CSV filenames containing `ubuntu`/`linux` and `windows`.

## Troubleshooting

- **`Could NOT find OpenSSL`:** pass `-DOPENSSL_ROOT_DIR=<path>` to CMake (or verify `D:/UIT/NT219/libs/openssl/<compiler>`).
- **Missing `libcrypto-*.dll` on Windows:** add the OpenSSL `bin\` folder to `PATH` or copy the DLL next to `aestool.exe`.
- **`scripts/bench.sh: bad interpreter` on Linux:** strip CRLF with `sed -i 's/\r$//' scripts/bench.sh`.
