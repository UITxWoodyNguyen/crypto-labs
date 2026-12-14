# Lab 6 — Post-Quantum Signatures & KEMs (`ML-DSA`, `ML-KEM`) Step-by-Step Guide

Complete cross-OS build, test, CLI, and standardized benchmark instructions for **Windows 10/11** (`MSVC`, `MinGW-w64 GCC`, `Clang`) and **Ubuntu 26.04.1 LTS** (`GCC`, `Clang`).

> **Note:** OpenSSL **3.5+** (Ubuntu 26.04.1 LTS system OpenSSL 3.5.5 or custom `~/Desktop/nt219lib/openssl/*`; Windows `D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}` OpenSSL 4.0.2) provides native **FIPS 203 (`ML-KEM-512/768/1024`)** and **FIPS 204 (`ML-DSA-44/65/87`)** — no `oqs-provider` or `nlohmann/json` package is needed (`include/pq/json.hpp` is self-implemented).

---

## 1. Windows Setup, Build & Test

### Prerequisites
- CMake ≥ 3.20
- One or more compilers:
  - **MSVC** (Visual Studio 2022/2026 x64 Developer Command Prompt)
  - **MinGW-w64 GCC** (`C:\msys64\mingw64\bin\g++.exe`)
  - **Clang** (`C:\msys64\mingw64\bin\clang++.exe`)
- Prebuilt OpenSSL 4.0.2 at `D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}`
- Python 3 + `numpy`, `pandas`, `matplotlib`, `scipy` (for `scripts\plot_bench.py`)

### Build & Run Unit Tests + KAT + Formula Demo (`ctest`)

Run from `d:\UIT\NT219\crypto-labs\lab6`:

#### Option A — MSVC (`build_windows_msvc\Release\`)
```bat
call "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
scripts\build_windows.bat msvc
```

#### Option B — MinGW-w64 GCC (`build_windows_gcc\`)
```bat
set PATH=C:\msys64\mingw64\bin;%PATH%
scripts\build_windows.bat gcc
```

#### Option C — Windows Clang (`build_windows_clang\`)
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
On Ubuntu **26.04.1 LTS** (system OpenSSL 3.5.5 already supports ML-DSA & ML-KEM):
```bash
sudo apt-get update
sudo apt-get install -y build-essential clang cmake git pkg-config libssl-dev catch2 python3 python3-numpy python3-pandas python3-matplotlib python3-scipy
```
*(If using Ubuntu 22.04/24.04 with system OpenSSL < 3.5, run `bash scripts/install_openssl35_linux.sh` first, or set `OPENSSL_ROOT_DIR=$HOME/Desktop/nt219lib/openssl/gcc`.)*

### Build & Test (`GCC` / `Clang`)
From `lab6/`:
```bash
# GCC -> build_ubuntu_gcc/
bash scripts/build_linux.sh gcc

# Clang -> build_ubuntu_clang/
bash scripts/build_linux.sh clang
```

---

## 3. CLI Verification & Functional Walkthrough

Set `PQTOOL` to your built executable (e.g. `build_windows_msvc\Release\pqtool.exe` on Windows MSVC, or `./build_ubuntu_gcc/pqtool` on Ubuntu):

```bash
# 1. Inspect parameter sets, NIST levels, and key/signature/ciphertext sizes
pqtool params

# 2. Run shipped NIST/FIPS Known Answer Tests (ML-KEM + ML-DSA)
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

# 7. Batch verification & batch decapsulation timing
pqtool batch-encaps --algo mlkem-512 --pub kem.pub --count 100 --outdir batch_kem
pqtool batch-decaps --algo mlkem-512 --priv kem.key --dir batch_kem --threads 4
```

---

## 4. Standardized Benchmarking Protocol (Run Manually)

1. **Before benchmarking:**
   - Windows: set Power Plan to **High performance** (`powercfg /s 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c`) and plug in AC power.
   - Ubuntu: set CPU governor to **performance** (`echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor`).
   - Close heavy background applications.

2. **Protocol parameters (enforced by `scripts/bench.bat` & `scripts/bench.sh`):**
   - Warm-up: `1.5 s` (`>= 1 s`) per case
   - Block size: `1,000` operations (`ops_per_block`, capped automatically for `1 MiB` and `8 MiB` payloads via `max_block_bytes = 64 MiB`)
   - Independent timed blocks: `RUNS=30` (`30 <= N <= 100`, configurable via `RUNS=100`)
   - Fixed synthetic payload PRNG: `xorshift64` with seed `0x9e3779b97f4a7c15` (never used for keys/nonces)

3. **Run benchmarks:**
   - **Windows (MSVC):**
     ```bat
     scripts\bench.bat msvc
     ```
     Outputs saved under `Output\windows\{benchmarks,logs,kat}\`.
   - **Ubuntu (GCC):**
     ```bash
     bash scripts/bench.sh gcc
     ```
     Outputs saved under `Output/ubuntu/{benchmarks,logs,kat}/`.

4. **Generate 95% Student-t CI Tables & Plots:**
   Once raw JSONs exist under `Output/windows/benchmarks/` and/or `Output/ubuntu/benchmarks/`:
   ```bash
   python scripts/plot_bench.py
   ```
   - Per-OS CSV tables: `Output/<os>/tables/`
   - Per-OS 95% Student-t CI PNG plots: `Output/<os>/plots/`
   - Cross-OS comparison CSV & ratio plots (when both OSes are present): `Output/compare/`
