# Lab 6 — Post-Quantum Cryptography (`ML-DSA`, `ML-KEM` & PQ Certificates)

Complete implementation, verification, and cross-OS benchmark guide for **Lab 6 (`pqtool` + `pqbench`)** on **Windows 10/11** (`MSVC`, `MinGW-w64 GCC`, `Clang`) and **Ubuntu LTS** (`GCC`, `Clang`). Master report: [docs/report.md](docs/report.md) · Root map: [../README.md](../README.md).

---

## Objective & Architecture

Implement, validate, and benchmark NIST post-quantum cryptographic standards (August 2024) using **OpenSSL >= 3.5** (native **FIPS 203** & **FIPS 204** support — tested with OpenSSL **4.0.2** on Windows and **3.5.5 / 4.0.2** on Ubuntu 26.04.1 LTS) and C++17 (no `oqs-provider`, no Crypto++, and no external `nlohmann/json`):
- **ML-DSA (FIPS 204):** `ML-DSA-44` (required, Level 2), `ML-DSA-65` (+5 bonus, Level 3), `ML-DSA-87` (Level 5) — hedged and deterministic signing, optional context strings (`0..255` bytes), multi-threaded `batch-verify`.
- **ML-KEM (FIPS 203):** `ML-KEM-512` (required, Level 1), `ML-KEM-768` (Level 3), `ML-KEM-1024` (Level 5) — encapsulation, decapsulation with Fujisaki–Okamoto implicit rejection, `batch-encaps`, multi-threaded `batch-decaps`.
- **Post-Quantum Certificate Mini-Project:** canonical JSON certificate (`pq::Json` self-written in `include/pq/json.hpp`), domain-separated with `pq-cert-v1`, rejecting unknown fields and ML-KEM CA keys (`cert-issue`, `cert-verify`, `cert-show`).
- **Bonus A (From-Primitives ML-KEM):** `formula_mlkem.{hpp,cpp}` implements NTT/INTT mod `3329`, `SampleNTT`, `SamplePolyCBD`, `Compress`/`Decompress`, K-PKE, and constant-time-masked FO implicit rejection, verified bit-for-bit against OpenSSL.
- **Bonus B (Timing Variance & Rejection Sampling):** `pqbench timing` (`N = 2,000`/group) and `pqbench signdist` (`hedged` vs `deterministic`).

```text
lab6/
├── CMakeLists.txt
├── README.md                          # Complete build, CLI, and benchmark guide
├── docs/report.md                     # Standalone Lab 6 technical report
├── kat/vectors.json                   # FIPS 203 / FIPS 204 KAT vectors (51 tests)
├── include/pq/                        # Public C++17 headers (incl. self-written json.hpp)
├── src/                               # Implementation + pqtool (main.cpp) + pqbench (bench_main.cpp)
├── tests/test_pq.cpp                  # Catch2 unit, negative, cert, CLI & formula tests (19 cases)
├── Output/                            # Saved Windows, Ubuntu & cross-OS evidence/plots
└── scripts/
    ├── build_windows.bat              # Windows msvc | gcc | clang build + ctest
    ├── build_linux.sh                 # Ubuntu gcc | clang build + ctest
    ├── bench.bat / bench.sh           # Standardized N>=30 warmup/block benchmark runners
    ├── plot_bench.py                  # 95% Student-t CI summaries & cross-OS plots
    └── install_openssl35_linux.sh     # Optional OpenSSL 3.5 builder for Ubuntu 22.04/24.04
```

---

## 1. Windows Setup, Build & Test

### Prerequisites
- CMake ≥ 3.20
- One or more compilers:
  - **MSVC** (Visual Studio 2022/2026 x64 Developer Command Prompt, `/MT`)
  - **MinGW-w64 GCC** (`C:\msys64\mingw64\bin\g++.exe`)
  - **Clang** (`C:\msys64\mingw64\bin\clang++.exe`)
- Prebuilt OpenSSL 4.0.2 at `D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}` (Catch2 v3.5.3 is found locally or fetched automatically via tarball `FetchContent`).
- Python 3 + `numpy`, `pandas`, `matplotlib`, `scipy` (for `scripts\plot_bench.py`).

### Build & Run CTest (`pq_tests`, `pqtool_kat`, `pqtool_formula_demo`)
Run from `d:\UIT\NT219\crypto-labs\lab6`:

- **Option A — MSVC (`build_windows_msvc\Release\`):**
  ```bat
  call "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
  scripts\build_windows.bat msvc
  ```
- **Option B — MinGW-w64 GCC (`build_windows_gcc\`):**
  ```bat
  set PATH=C:\msys64\mingw64\bin;%PATH%
  scripts\build_windows.bat gcc
  ```
- **Option C — Windows Clang (`build_windows_clang\`):** *(runs full CTest cleanly because Lab 6 links OpenSSL only without Crypto++)*
  ```bat
  set PATH=C:\msys64\mingw64\bin;%PATH%
  scripts\build_windows.bat clang
  ```
Clean all Windows build folders:
```bat
scripts\build_windows.bat clean
```

---

## 2. Ubuntu Linux Setup, Build & Test

### Prerequisites
On Ubuntu **26.04.1 LTS** (system OpenSSL ≥ 3.5 already supports ML-DSA & ML-KEM):
```bash
sudo apt-get update
sudo apt-get install -y build-essential clang cmake git pkg-config libssl-dev catch2 \
    python3 python3-numpy python3-pandas python3-matplotlib python3-scipy
```
*(If using Ubuntu 22.04/24.04 with system OpenSSL < 3.5, run `bash scripts/install_openssl35_linux.sh` first, or set `OPENSSL_ROOT_DIR=$HOME/Desktop/nt219lib/openssl/gcc`.)*

### Build & Test (`GCC` / `Clang`)
From `lab6/`:
```bash
bash scripts/build_linux.sh gcc     # -> build_ubuntu_gcc/
bash scripts/build_linux.sh clang   # -> build_ubuntu_clang/
```
Out-of-source manual build:
```bash
cmake -S . -B build_ubuntu_gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_gcc --parallel
ctest --test-dir build_ubuntu_gcc --output-on-failure
```

---

## 3. CLI Verification & Functional Walkthrough (`pqtool`)

Set `pqtool` to your built executable (`build_windows_msvc\Release\pqtool.exe` on Windows MSVC, or `./build_ubuntu_gcc/pqtool` on Ubuntu):

```bash
# 1. Inspect parameter sets, NIST levels, and key/signature/ciphertext sizes
pqtool params

# 2. Run shipped NIST/FIPS Known Answer Tests (51 vectors: ML-KEM + ML-DSA)
pqtool --kat kat/vectors.json

# 3. Verify Bonus A from-primitives ML-KEM (NTT, SampleNTT, CBD, FO) bit-for-bit vs OpenSSL
pqtool formula-demo

# 4. ML-DSA-44 / ML-DSA-65 Keygen, Sign (hedged/deterministic, context), Verify
pqtool keygen --algo mldsa-44 --pub alice.pub --priv alice.key
pqtool sign   --algo mldsa-44 --priv alice.key --text "Hello PQ World" --out msg.sig
pqtool verify --algo mldsa-44 --pub alice.pub --sig msg.sig --text "Hello PQ World"

# 5. ML-KEM-512 Keygen, Encaps, Decaps (and implicit rejection check)
pqtool keygen --algo mlkem-512 --pub kem.pub --priv kem.key
pqtool encaps --algo mlkem-512 --pub kem.pub --ct ct.bin --ss ss_sender.bin
pqtool decaps --algo mlkem-512 --priv kem.key --ct ct.bin --ss ss_recv.bin --expect ss_sender.bin

# 6. Post-Quantum Certificate Mini-Project
pqtool keygen      --algo mldsa-65 --pub ca.pub --priv ca.key
pqtool cert-issue  --ca-priv ca.key --ca-algo mldsa-65 --subject "alice@uit.edu.vn" --subject-algo mldsa-44 --subject-pub alice.pub --out alice.cert.json
pqtool cert-verify --ca-pub ca.pub --ca-algo mldsa-65 --cert alice.cert.json --expect-issuer PQ-CA
pqtool cert-show   --cert alice.cert.json

# 7. Batch verification & batch decapsulation
pqtool batch-encaps --algo mlkem-512 --pub kem.pub --count 100 --outdir batch_kem
pqtool batch-decaps --algo mlkem-512 --priv kem.key --dir batch_kem --threads 4
```

---

## 4. Standardized Benchmarking Protocol (`sigbench-v2` / `pqbench`)

1. **Before benchmarking:**
   - Windows: set Power Plan to **High performance** (`powercfg /s 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c`) and plug in AC power.
   - Ubuntu: set CPU governor to **performance** (`echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor`).
   - Close heavy background applications.
2. **Protocol parameters (enforced by `scripts/bench.bat` & `scripts/bench.sh`):**
   - Warm-up: `1.5 s` (`>= 1 s`) per case
   - Block size: `1,000` operations (`ops_per_block`, capped automatically for `1 MiB` and `8 MiB` payloads via `max_block_bytes = 64 MiB` to `64` and `8` ops)
   - Independent timed blocks: `RUNS=30` (`30 <= N <= 100`, configurable via `RUNS=100`)
   - Fixed synthetic payload PRNG: `xorshift64` with seed `0x9e3779b97f4a7c15` (never used for keys/nonces)
3. **Run benchmarks:**
   - **Windows (MSVC):** `scripts\bench.bat msvc` → outputs under `Output\windows\{benchmarks,logs,kat}\`
   - **Ubuntu (GCC):** `bash scripts/bench.sh gcc` → outputs under `Output/ubuntu/{benchmarks,logs,kat}/`
4. **Generate 95% Student-t CI Tables & Plots:**
   ```bash
   python scripts/plot_bench.py
   ```
   - Per-OS CSV tables: `Output/<os>/tables/`
   - Per-OS 95% Student-t CI PNG plots: `Output/<os>/plots/`
   - Cross-OS comparison CSV & ratio plots (when both OSes are present): `Output/compare/`

---

## Known Limitations

- On Windows, directory-inherited ACLs apply to private key files written by `--priv` (POSIX sets `0600` strictly).
- Requires OpenSSL ≥ 3.5; older distributions (e.g., Ubuntu 22.04/24.04) need `scripts/install_openssl35_linux.sh`.
- Formula-level ML-KEM (`formula_mlkem.{hpp,cpp}`) is strictly educational/un-audited and intended for testing/report analysis alongside OpenSSL's FIPS-validated provider.
