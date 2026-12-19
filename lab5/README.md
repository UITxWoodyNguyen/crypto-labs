# Lab 5 — Classical Digital Signatures (`ECDSA`, `RSA-PSS`)

`sigtool` is a C++17 CLI for generating keys and producing/verifying **detached digital signatures** with **ECDSA** (`ecdsa-p256`, `ecdsa-p384`; deterministic RFC 6979 nonces via **Crypto++ 8.9.0**) and **RSA-PSS-3072** (`rsa-pss-3072`, SHA-256/SHA-384, MGF1, `salt = hashLen`, `e = 65537` via **OpenSSL 4.0.2 EVP**). `sigbench` is the standardized benchmark engine; `scripts/plot_bench.py` and `benchmark/lab5_benchmark.ipynb` generate statistics (Mean, Median, SD, 95% Student-t CI) and cross-OS plots under `Output/`.

> Educational code. Keys committed to the repo or KAT files are test keys only. Master report: [../docs/report.tex](../docs/report.tex) ([../docs/NT219_Report.pdf](../docs/NT219_Report.pdf)) · Root map: [../README.md](../README.md).

---

## Features

- ECDSA P-256 (required) and P-384 (+5 bonus) with deterministic nonces (`CryptoPP::ECDSA_RFC6979`).
- RSA-PSS-3072 (`e = 65537`, SHA-256 or optional SHA-384, MGF1, `salt = hashLen` random salt per signature via OpenSSL EVP).
- Strict PKCS#8 / SPKI key parsing (PEM/DER); detached signatures in raw / DER / hex / base64.
- Fail-closed exit codes (`0..9`), multi-threaded `batch-verify`, `--kat` runner (`53` vectors), `--key` alias alongside `--priv`/`--pub`.
- Bonus `formula-demo` (primitive EC/RSA/PSS math) and `sigbench timing` (`N = 2,000`/group timing variance check).

---

## Dependencies & Library Layout

| Component | Version | Notes |
|---|---|---|
| CMake | `>= 3.20` | Out-of-source builds (`build_<os>_<compiler>/`) |
| C++ compiler | C++17 | MSVC `/W4 /MT`, MinGW-w64 GCC, MSYS2 Clang, Ubuntu GCC & Clang |
| OpenSSL | `4.0.2` (`>= 3.0`) | Keys, PEM/DER, RSA-PSS (`D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}` on Win; `~/Desktop/nt219lib/openssl/{gcc,clang}` or `libssl-dev` on Ubuntu) |
| Crypto++ | `8.9.0` (`>= 8.0`) | ECDSA RFC 6979 (`D:/UIT/NT219/libs/cryptopp` on Win; `~/Desktop/nt219lib/cryptopp/{gcc,clang}` or `libcrypto++-dev` on Ubuntu) |
| `nlohmann-json` | `>= 3.9` | Auto-fetched (`v3.11.3`) if missing |
| Catch2 | `v3` | Auto-fetched (`v3.5.3`) if missing |
| Python 3 | `>= 3.9` | `pip install -r benchmark/requirements.txt` (`numpy`, `pandas`, `matplotlib`, `scipy`) |

### Ubuntu Fresh Setup

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake git pkg-config python3 python3-pip
# Installs crypto deps via apt automatically if ~/Desktop/nt219lib is absent:
bash scripts/build_linux.sh gcc --install-deps
python3 -m pip install -r benchmark/requirements.txt
```

---

## Build & Test (`CTest`)

Both `scripts/build_windows.bat` and `scripts/build_linux.sh` configure **Release**, compile, and run `ctest` (`sig_tests`, `sigtool_kat`, `sigtool_cli_e2e`) without running timed benchmarks.

### Windows 10 (MSVC, MinGW-w64 GCC, Clang)

Open an **x64 Visual Studio Developer Command Prompt** (for MSVC) or add `C:\msys64\mingw64\bin` to `PATH` (for GCC/Clang), then run from `lab5\`:

```bat
scripts\build_windows.bat msvc
scripts\build_windows.bat gcc
scripts\build_windows.bat clang
```

> **ABI note:** Windows Clang compiles and links `sig_core`, `sigtool.exe`, and `sigbench.exe` cleanly with `-Werror`, but skips runtime CTest/KAT execution due to the prebuilt `library/clang/libcryptopp.a` ABI mismatch. Use **MSVC** or **MinGW-w64 GCC** for runtime verification and benchmarks.

### Ubuntu 26.04.1 LTS (GCC & Clang)

```bash
bash scripts/build_linux.sh gcc     # -> build_ubuntu_gcc/{sigtool,sigbench}
bash scripts/build_linux.sh clang   # -> build_ubuntu_clang/{sigtool,sigbench}
```

Prebuilt Windows binaries are at `release/windows/{sigtool.exe,sigbench.exe,sig_tests.exe}`.

---

## CLI Verification, KAT & Bonus Formula Demo

Replace `sigtool` with `build_windows_msvc\Release\sigtool.exe` (Windows) or `./build_ubuntu_gcc/sigtool` (Ubuntu):

```bash
sigtool --help
sigtool --kat kat/vectors.json      # 53/53 vectors
sigtool formula-demo

# 1. Generate ECDSA-P256, ECDSA-P384 (+5 bonus), and RSA-PSS-3072 key pairs
sigtool keygen --algo ecdsa-p256 --pub work_demo/ec256.pub.pem --priv work_demo/ec256.priv.pem
sigtool keygen --algo ecdsa-p384 --pub work_demo/ec384.pub.pem --priv work_demo/ec384.priv.pem
sigtool keygen --algo rsa-pss-3072 --pub work_demo/rsa.pub.pem --priv work_demo/rsa.priv.pem

# 2. Sign & verify detached signatures (UTF-8, raw/der/hex/base64, or --key alias)
sigtool sign   --algo ecdsa-p256 --priv work_demo/ec256.priv.pem --text "NT219 Lab 5 UTF-8" --out work_demo/msg.sig
sigtool verify --algo ecdsa-p256 --pub  work_demo/ec256.pub.pem  --sig  work_demo/msg.sig   --text "NT219 Lab 5 UTF-8"

# 3. Negative checks (expected non-zero rejection)
sigtool verify --algo ecdsa-p256 --pub  work_demo/ec256.pub.pem  --sig  work_demo/msg.sig   --text "NT219 Tampered"
sigtool sign   --algo ecdsa-p256 --priv work_demo/ec256.priv.pem --hash sha384              --text "policy test"
```

---

## Standardized Benchmarking (`sigbench-v2`) & 95% CI Plots

1. **Environment preparation:**
   - Windows: set Power Plan to **High performance** (`powercfg /setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c`).
   - Ubuntu: set CPU governor to **performance** (`sudo cpupower frequency-set -g performance`).
   - Plug in AC power and close heavy background tasks.
2. **Protocol parameters:**
   - Warm-up: `1.5 s` per hash / sign / verify case (`<= 1.0 s`, at least 1 pass for RSA-3072 keygen).
   - Message sizes: `1 KiB`, `16 KiB`, `1 MiB`, `8 MiB`.
   - Block size: `1,000 ops/block` at `1 KiB` and `16 KiB`; automatically capped via `max_block_bytes = 64 MiB` (`64 ops` at `1 MiB`, `8 ops` at `8 MiB`); `1 op/sample` for RSA-3072 keygen.
   - Independent timed runs: `RUNS=30` default (`30 <= N <= 100`).
   - Deterministic payload PRNG: `xorshift64` seed `0x9e3779b97f4a7c15` (never used for keys, nonces, or PSS salt).
3. **Run benchmarks & plot:**
   - Windows: `scripts\bench.bat msvc` then `python scripts\plot_bench.py`
   - Ubuntu: `bash scripts/bench.sh gcc` then `python3 scripts/plot_bench.py`
   - *(Optional on Ubuntu: run `benchmark/lab5_benchmark.ipynb` with `RUN_ACCEL = True` to measure `OPENSSL_ia32cap` hardware-acceleration impact.)*
4. **Generated artifacts under `Output/`:**
   - Per-OS (`Output/<os>/`): `logs/hardware.json`, `kat/kat_results.txt`, `benchmarks/*.json`, `tables/*.csv`, and `plots/{latency_vs_size,throughput_ops_sec,keygen_latency,hash_dominance,timing_variance}.png`.
   - Cross-OS (`Output/compare/` when both OSes exist): `cross_os_summary.csv` and `cross_os_latency_ratio.png`.

---

## Known Limitations

- Private keys are stored unencrypted (encrypted PEM is rejected without prompting); file mode `0600` is enforced on POSIX only.
- ECDSA signatures are not low-`s` normalized (malleable `(r, n − s)`); DER parsing is strict and raw parsing is fixed-width.
- P-256 accepts only SHA-256; public points must be uncompressed internally.
- `formula-demo` is intentionally variable-time and educational only; RSA modular exponentiation takes several seconds.
- Windows Clang skips runtime CTest/KAT execution due to the prebuilt Crypto++ ABI mismatch; use `msvc` or `gcc` for runtime verification and benchmarks.
- Ubuntu release binaries are not yet stored in `release/ubuntu/`; build on Ubuntu when packaging final binaries.
