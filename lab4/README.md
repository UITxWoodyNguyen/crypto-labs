# Lab 4 — Hash Functions, X.509 Verification, TLS 1.3 & Educational Attacks

This C++17 lab builds two executables:
- **`hashtool`:** SHA-2 (`sha224/256/384/512`), SHA-3 (`sha3-224/256/384/512`), SHAKE XOF (`shake128/256`), NIST KAT runner (`82` vectors), X.509 v3 Canonical DER verifier (`cert-verify`), deterministic synthetic payload generator (`gen-data`), and constant-memory hash benchmarks (`stream` 1 MiB / `mmap` 256 MiB).
- **`length_extension_demo`:** offline educational demonstration of SHA-256 length-extension attacks against naive `SHA256(key || message)` with HMAC-SHA256 / SHA3-256 mitigations.

> **Ethics notice:** All attack demos (length extension and MD5 collision) are strictly offline educational sandbox exercises on synthetic files.

See the [root README](../README.md) for the repository map and the master report ([`docs/report.tex`](../docs/report.tex), [`docs/NT219_Report.pdf`](../docs/NT219_Report.pdf)) for full analysis and cross-platform plots.

---

## Dependencies & Versions

| Component | Version | Notes |
|---|---|---|
| CMake | `>= 3.20` | Out-of-source builds (`build_<os>_<compiler>/`) |
| C++ compiler | C++17 | MSVC (`/MT`), MinGW-w64 GCC, Ubuntu GCC/Clang |
| OpenSSL | `4.0.2` (`>= 3.0`) | EVP hashing & X.509 (`D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}` on Win; `~/Desktop/nt219lib/openssl/{gcc,clang}` or `/usr` on Ubuntu) |
| Crypto++ | `8.9.0` | `D:/UIT/NT219/libs/cryptopp` (Win); `~/Desktop/nt219lib/cryptopp/{gcc,clang}` or `libcrypto++-dev` (Ubuntu) |
| Catch2 | `v3` | Local or auto-fetched (`v3.5.3`) via `FetchContent` |
| Python 3 | `>= 3.9` (optional) | `numpy`, `pandas`, `matplotlib` (and optional `scipy`) for `scripts/plot_bench.py` |
| Optional tools | Apache 2.4, `hashclash` | Only for local TLS 1.3 deployment and MD5 collision demo |

### Ubuntu Dependency Setup

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake g++ clang git libssl-dev \
    libcrypto++-dev apache2 openssl linux-tools-common \
    python3 python3-numpy python3-pandas python3-matplotlib python3-scipy
```

---

## Build & Test

Run all commands from `lab4/`. Preserve exact uppercase `Output/` casing on Linux.

### Windows 10 (MSVC & MinGW-w64)

```powershell
# Option A: MSVC (from x64 Visual Studio Developer Command Prompt)
cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_msvc --config Release
ctest --test-dir build_windows_msvc -C Release --output-on-failure

# Option B: MinGW-w64 GCC
cmake -S . -B build_windows_gcc -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_gcc -j
ctest --test-dir build_windows_gcc --output-on-failure
```

### Ubuntu 26.04.1 LTS (GCC & Clang)

```bash
# GCC
cmake -S . -B build_ubuntu_gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_gcc --parallel
ctest --test-dir build_ubuntu_gcc --output-on-failure

# Clang
cmake -S . -B build_ubuntu_clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_clang --parallel
ctest --test-dir build_ubuntu_clang --output-on-failure
```

*(Pass `-DOPENSSL_ROOT_DIR=/usr` if using system OpenSSL instead of `~/Desktop/nt219lib/openssl/...`.)*

Prebuilt Windows binaries are at `release/windows/{hashtool.exe,length_extension_demo.exe}`.

---

## CLI Quick Reference & Examples

Use `hashtool --help` for encodings, legacy flags (`--allow-legacy` for MD5/SHA-1), and exit codes (`0..4`).

```text
hashtool hash --algo sha256 (--in FILE | --text "...") [--out FILE]
hashtool hash --algo shake256 (--in FILE | --text "...") --outlen N
hashtool cert-verify --cert FILE [--issuer FILE] [--out report.json]
hashtool gen-data --size 1048576 --out 1MB.bin [--seed 0x9e3779b97f4a7c15]
hashtool bench --algo sha256 --in FILE [--io stream|mmap] [--runs 30] [--ops-per-block N] [--data-seed HEX] [--csv FILE]
hashtool --kat tests/vectors/nist_hash_vectors.json
hashtool --list-algos
length_extension_demo selftest --out-dir Output/<os>/attacks/length_extension
```

```bash
# Basic hashing & XOF
hashtool hash --algo sha256 --text "NT219 Lab 4"
hashtool hash --algo shake256 --text "NT219" --outlen 64

# Deterministic 1 MiB synthetic payload (identical SHA-256 on Windows & Ubuntu)
hashtool gen-data --size 1048576 --seed 0x9e3779b97f4a7c15 --out 1MB.bin
hashtool hash --algo sha256 --in 1MB.bin
# Expected: f29fb072131fcfc725b5ec446ad19960b2b1b4fd78a3cbf5867009111fe602e0

# NIST KAT (82/82 vectors), X.509 verification, and offline Length Extension demo
hashtool --kat tests/vectors/nist_hash_vectors.json
hashtool cert-verify --cert path/to/server.crt --issuer path/to/ca.crt
length_extension_demo selftest --out-dir Output/ubuntu/attacks/length_extension
```

### Optional Local Apache TLS 1.3 & MD5 Collision Demo

- **Windows Apache TLS 1.3** (Administrator prompt, Apache 2.4 in `C:\Apache24`):
  ```bat
  pki_tls\install_apache_tls.bat C:\Apache24
  "C:\Apache24\bin\httpd.exe" -k install
  "C:\Apache24\bin\httpd.exe" -k start
  pki_tls\tls_check.bat C:\Apache24 localhost 443
  ```
- **Ubuntu Apache TLS 1.3** (port `8443`):
  ```bash
  bash pki_tls/gen_local_pki.sh
  bash pki_tls/apache_linux_demo.sh start
  bash pki_tls/tls_check.sh localhost 8443 pki_tls/out/ca.crt Output/ubuntu/test_results/tls_verification.log
  bash pki_tls/apache_linux_demo.sh stop
  ```
- **MD5 Collision (`hashclash` / `md5_fastcoll` on Ubuntu):**
  ```bash
  python3 attacks/md5_collision/make_md5_collision_demo.py \
    --fastcoll ~/hashclash/bin/md5_fastcoll \
    --out-dir Output/ubuntu/attacks/md5_collision \
    --hashtool ./build_ubuntu_gcc/hashtool
  ```

---

## Standardized Benchmark Protocol

1. **Adaptive `ops_per_block`:** one operation hashes the full file once (`open -> stream/mmap -> hash -> finalize`). Default `ops_per_block = clamp(floor(128 MiB / size_bytes), 1, 1000)`:
   - `<= 128 KiB` → `1000 ops/block`
   - `1 MB` (`1,048,576 B`) → `128 ops/block` (eliminates Windows `GetProcessTimes` `15.625 ms` quantization)
   - `100 MB` / `1 GB` → `1 op/block`
   *(Override with `--ops-per-block N` or `OPS_PER_BLOCK`.)*
2. **Deterministic cross-OS payloads:** `hashtool gen-data --size <bytes> --seed 0x9e3779b97f4a7c15` (never used for keys/IVs/nonces). Both OSes must match `f29fb072131fcfc725b5ec446ad19960b2b1b4fd78a3cbf5867009111fe602e0` at `1MB`.
3. **14-column CSV schema:**
   ```text
   os,algorithm,io_mode,size_label,size_bytes,ops_per_block,block_bytes,run_id,block_elapsed_ms,elapsed_ms,throughput_mbps,cpu_ms,warmup_sec,data_seed
   ```
4. **Running full evidence scripts & 95% Student-t CI plots:**
   - Windows: pin **High performance** (`powercfg /setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c`), then run `scripts\run_tests_and_bench.bat` (set `OS_DIR` to avoid overwriting saved evidence; `QUICK=1 RUNS=5` for smoke checks).
   - Ubuntu: pin `performance` governor (`echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor`), then run `bash scripts/run_tests_and_bench.sh`.
   - Generate summaries and 300 DPI plots synced to `docs/image/lab4/`:
     ```bash
     python3 scripts/plot_bench.py --out-dir Output/ubuntu/benchmarks --sync-docs-images ../docs/image/lab4
     ```

---

## Troubleshooting

| Platform | Symptom | Cause & Fix |
|---|---|---|
| Both | `Could NOT find CryptoPP` / `OpenSSL` | Verify configured paths (`D:/UIT/NT219/libs/...` or `~/Desktop/nt219lib/...`, or `-DOPENSSL_ROOT_DIR=/usr`) and clean build dir. |
| Windows | Missing `libcrypto-*.dll` | Add OpenSSL `bin\` directory to `PATH` or copy DLL next to `hashtool.exe`. |
| Windows | `WARNING: legacy CSV schema` | Existing CSV uses the old 9-column schema; re-run `scripts\run_tests_and_bench.bat` / `.sh` to generate the 14-column format. |
| Windows | `curl.exe` TLS 1.3 `SEC_E_ILLEGAL_MESSAGE` | Windows Schannel quirk on local Apache config; verify with `openssl s_client` via `pki_tls\tls_check.bat`. |
| Ubuntu | `run_tests_and_bench.sh: \r: command not found` | Strip CRLF: `sed -i 's/\r$//' scripts/run_tests_and_bench.sh`. |
| Ubuntu | `cpupower` unsupported in VM | Pin host power profile and record `scaling_governor: n/a`. |

## Known Limitations

- `hashtool cert-verify` checks a single issuer hop and static X.509 extensions without live CRL/OCSP stapling.
- Weak algorithms (`md5`, `sha1`) are blocked fail-closed by default unless `--allow-legacy` is passed explicitly.
- Bonus chosen-prefix MD5 certificate forgery is not implemented (only benign C++ program collision via `fastcoll` + custom SHA-256 length extension).
- Ubuntu release binaries are not yet stored in `release/ubuntu/`; build on Ubuntu when packaging final binaries.
