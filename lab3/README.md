# Lab 3 — RSA-OAEP and Hybrid Encryption (`rsatool`)

This C++17 lab provides the `rsatool` CLI for **RSA-OAEP (SHA-256 / MGF1)** and automatic hybrid encryption with **AES-256-GCM** (Digital Envelope) for larger messages, together with Catch2 unit/negative tests, KATs, hardware metadata capture, synchronized benchmarking (`N = 100`), and 95% Student-t CI plotting across **Windows 10** and **Ubuntu 26.04.1 LTS**.

See the [root README](../README.md) for the repository map and the master report ([`docs/report.tex`](../docs/report.tex), [`docs/NT219_Report.pdf`](../docs/NT219_Report.pdf)) for full analysis and cross-platform plots.

---

## Dependencies & Versions

| Component | Version | Notes |
|---|---|---|
| CMake | `>= 3.20` | Out-of-source builds (`build_<os>_<compiler>/`) |
| C++ compiler | C++17 | MSVC (`/MT`), MinGW-w64 GCC, Ubuntu GCC/Clang |
| OpenSSL | `4.0.2` (`>= 3.0`) | EVP API for RSA-OAEP & AES-256-GCM (`D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}` on Win; `~/Desktop/nt219lib/openssl/{gcc,clang}` or `/usr` on Ubuntu) |
| Crypto++ | `8.9.0` | `D:/UIT/NT219/libs/cryptopp` (Win); `~/Desktop/nt219lib/cryptopp/{gcc,clang}` or `libcrypto++-dev` (Ubuntu) |
| Catch2 | `v3` | Local or auto-fetched (`v3.5.3`) via `FetchContent` |
| Python 3 | `>= 3.9` (optional) | `numpy`, `pandas`, `matplotlib` (and `jupyter` for `notebooks/lab3_eval.ipynb`) |

### Ubuntu Dependency Setup

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake g++ clang git libssl-dev \
    libcrypto++-dev linux-tools-common \
    python3 python3-numpy python3-pandas python3-matplotlib
```

---

## Build & Test

Run all commands from `lab3/`.

### Windows 10 (MSVC & MinGW-w64)

Run MSVC commands from an **x64 Visual Studio Developer Command Prompt**:

```bat
scripts\build_windows_msvc.bat
```

Or with MinGW-w64 GCC:

```bat
scripts\build_windows_mingw.bat
```

Manual CMake (MSVC):

```bat
cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_msvc --config Release
ctest --test-dir build_windows_msvc -C Release --output-on-failure
```

Expected: `26/26` tests passed (Catch2 unit/negative tests + `kat_runner`).

### Ubuntu 26.04.1 LTS (GCC & Clang)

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

*(Pass `-DOPENSSL_ROOT_DIR=/usr` if using system OpenSSL instead of `~/Desktop/nt219lib/openssl/...`.)*

Prebuilt binaries are available at `Release/windows/rsatool.exe` and `Release/ubuntu/rsatool`.

---

## CLI Quick Reference & Examples

Show all options with `rsatool --help`.

```text
rsatool keygen  --bits 3072|4096 --pub pub.pem --priv priv.pem
rsatool encrypt (--in FILE | --text "...") --pub pub.pem [--out FILE] [--label L]
rsatool decrypt (--in FILE | --text "...") --priv priv.pem [--out FILE] [--label L]
rsatool bench   [--what rsa|hybrid|all] [--bits 3072|4096|both]
                [--runs 100] [--keygen-runs 100] [--rsa-block 100] [--hybrid-block 0]
                [--warmup 1.0] [--keygen-warmup 1.0] [--csv FILE] [--hw-json hw.json]
rsatool --kat tests/vectors/rsa_oaep_vectors.json
```

Plaintexts within the RSA-OAEP limit (`318 B` for RSA-3072, `446 B` for RSA-4096) use direct RSA-OAEP; larger inputs automatically wrap a 256-bit DEK in an AES-256-GCM JSON envelope.

```bash
# KAT & automated CLI demo
rsatool --kat tests/vectors/rsa_oaep_vectors.json --verbose
# Windows: scripts\demo.bat build_windows_msvc   |   Ubuntu: bash scripts/demo.sh build_ubuntu_gcc

# 1. Generate RSA-3072 key pair (saves PEM, DER, and metadata JSON)
rsatool keygen --bits 3072 --pub work/pub.pem --priv work/priv.pem

# 2. Direct RSA-OAEP encryption with optional label
rsatool encrypt --pub work/pub.pem --text "NT219 Lab 3" --label "CTX" --out work/ct.bin
rsatool decrypt --priv work/priv.pem --in work/ct.bin --label "CTX"

# 3. Automatic Hybrid AES-256-GCM envelope (> 318 B)
python3 -c "open('work/big.bin','wb').write(b'A'*1048576)"
rsatool encrypt --pub work/pub.pem --in work/big.bin --out work/env.json --verbose
rsatool decrypt --priv work/priv.pem --in work/env.json --out work/big.dec
```

---

## Synchronized Benchmark Protocol (`N = 100`)

1. **Unchunked `ops/block` policy:**
   - Every RSA-OAEP (`32 B`) and AES-256-GCM / Hybrid (`1 KiB`, `1 MiB`, `100 MiB`) measurement executes complete unchunked operations.
   - `RSA keygen`: `1 op/block` (`--keygen-runs 100`).
   - `RSA-OAEP enc/dec`: `100 ops/block` (`--rsa-block 100`).
   - `AES-256-GCM / Hybrid` (`--hybrid-block 0` via `hybrid_block_for()`, targeting `~128 MiB/block`, clamped to `[1, 1000]`): `1 KiB → 1000`, `1 MiB → 128`, `100 MiB → 1` (override with `--hybrid-block N` or `HYBRID_BLOCK`).
2. **RSA Keygen warm-up:** defaults to `--keygen-warmup 1.0` (at least 1 keygen pass before timing; pass `0` only for explicit cold-start studies).
3. **Cross-system sync:** C++, `scripts/bench.bat`, `scripts/bench.sh`, `notebooks/lab3_eval.ipynb`, CSVs, and [`docs/report.tex`](../docs/report.tex) all standardize on `N = 100`.
4. **Hardware metadata (`--hw-json`):** records CPU, threads, RAM, `storage_type` (NVMe/SSD/HDD), compiler + `compiler_flags`, `build_type`, OpenSSL version, and `power_plan_or_governor`.
5. **Running benchmarks & plotting (95% Student-t CI):**
   - Windows: set High performance (`powercfg /setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c`), then run `scripts\bench.bat build_windows_msvc`.
   - Ubuntu: set `performance` governor (`echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor`), then run `bash scripts/bench.sh build_ubuntu_gcc`.
   - Plot all 7 figures (4 per-OS + 3 cross-OS ratio plots using first-order error propagation) and sync to `docs/image/lab3/`:
     ```bash
     python3 scripts/plot_bench.py --sync-docs-images ../docs/image/lab3
     ```
   - *(Optional notebook: `jupyter nbconvert --to notebook --execute notebooks/lab3_eval.ipynb --inplace`.)*

---

## Troubleshooting

| Platform | Symptom | Cause & Fix |
|---|---|---|
| Windows | `ERROR: run from an x64 Visual Studio Developer Command Prompt` | Launch the x64 Native Tools Command Prompt (or run `vcvars64.bat`) before `scripts\build_windows_msvc.bat`. |
| Windows | Missing `libcrypto-3-x64.dll` / `libcrypto-4-x64.dll` | Add `D:\UIT\NT219\libs\openssl\<compiler>\bin` to `PATH` or copy DLL next to `rsatool.exe`. |
| Ubuntu | `scripts/bench.sh: $'\r': command not found` | Convert CRLF to LF: `sed -i 's/\r$//' scripts/bench.sh`. |
| Ubuntu | `Could NOT find OpenSSL` / `CryptoPP` | Verify `~/Desktop/nt219lib/...` or pass `-DOPENSSL_ROOT_DIR=/usr`, then reconfigure cleanly. |
| Both | Missing 3 `cross_os_*` plots | Ensure both `Output/windows/csv/bench_windows_msvc.csv` and `Output/ubuntu/csv/bench_ubuntu_gcc.csv` exist before running `scripts/plot_bench.py`. |

## Known Limitations

- Private keys are stored unencrypted for lab automation; protect generated `.pem`/`.der` files locally.
- Pure RSA-OAEP cannot encrypt payloads larger than `318 B` (RSA-3072) or `446 B` (RSA-4096) and automatically transitions to the hybrid AES-256-GCM envelope.
- Preserve exact uppercase `Output/` casing on Linux.
- The bonus post-quantum hybrid KEM and constant-time OAEP modules are experimental educational extensions.
