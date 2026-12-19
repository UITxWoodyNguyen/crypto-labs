# Lab 1 — Symmetric Encryption with Crypto++ (`aestool`)

Lab 1 wraps **Crypto++ 8.9.0** AES primitives in the C++17 `aestool` CLI with strict misuse prevention, NIST Known Answer Tests (KATs), negative tests, cross-OS benchmarking, and an optional PyQt6 GUI.

See the [root README](../README.md) for the repository map and the master report ([`docs/report.tex`](../docs/report.tex), [`docs/NT219_Report.pdf`](../docs/NT219_Report.pdf)) for full analysis and cross-platform plots.

---

## Supported Modes & Security Guardrails

- **Block & stream modes (non-AEAD):** `ecb`, `cbc`, `ofb`, `cfb`, `ctr`, `xts`
- **Authenticated modes (AEAD):** `ccm`, `gcm` (with `--aead`, `--aad`, `--aad-text`, and strict tag verification)
- **ECB protection:** emits a warning and blocks inputs larger than `16 KiB` unless `--allow-ecb` is passed.
- **IV / Nonce handling:** enforces exact per-mode lengths, generates missing IVs/nonces with `CryptoPP::AutoSeededRandomPool`, persists metadata to `<cipher>.json`, and rejects key/mode/nonce reuse for `ctr`, `ccm`, and `gcm`.
- **Fail-closed I/O:** failed AEAD authentication never writes plaintext output.

---

## Dependencies & Versions

| Component | Version | Notes |
|---|---|---|
| CMake | `>= 3.20` | Out-of-source builds (`build_<os>_<compiler>/`) |
| C++ compiler | C++17 | MSVC (`/MT`), MinGW-w64 GCC, MSYS2 Clang, Ubuntu GCC/Clang |
| Crypto++ | `8.9.0` (`>= 8.9`) | `D:/UIT/NT219/libs/cryptopp` (Win); `~/Desktop/nt219lib/cryptopp/{gcc,clang}` (Ubuntu) |
| OpenSSL | `4.0.2` (optional ref) | Only if configured by local environment |
| Catch2 | `v3` | Local or auto-fetched via `FetchContent` |
| Python / PyQt6 | Python 3.9+ (optional) | Only for `gui/aestool_gui.py` and `scripts/plot_bench.py` |

### Ubuntu Dependency Setup

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake g++ clang git libcrypto++-dev python3 python3-numpy python3-pandas python3-matplotlib
```

---

## Build & Test

Run all commands from `lab1/`.

### Windows 10

Run MSVC commands from an **x64 Visual Studio Developer Command Prompt**. Ensure `C:\msys64\mingw64\bin` is on `PATH` for GCC/Clang.

```bat
scripts\build_windows.bat msvc
scripts\build_windows.bat gcc
scripts\build_windows.bat clang
```

Manual CMake (MSVC):

```bat
cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_msvc --config Release
ctest --test-dir build_windows_msvc -C Release --output-on-failure
```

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

CTest runs the unit test suite, NIST KAT runner (`9/9` vectors), and CLI negative tests.

Prebuilt binaries are available at `release/windows/aestool_msvc.exe` and `release/ubuntu/aestool_gcc`.

---

## CLI Quick Start

Replace `aestool` with `build_windows_msvc\Release\aestool.exe` on Windows or `./build_ubuntu_gcc/aestool` on Ubuntu. Create `work/` first.

```bash
aestool --help
aestool keygen --bits 256 --out work/key.bin

# Authenticated encryption (AES-256-GCM) with sidecar metadata (<cipher>.json)
aestool encrypt --mode gcm --aead --key work/key.bin --aad-text "NT219" \
  --in work/plain.bin --out work/cipher.bin
aestool decrypt --mode gcm --aead --key work/key.bin --aad-text "NT219" \
  --in work/cipher.bin --out work/recovered.bin

# Override ECB 16 KiB safety cap (demonstration only)
aestool encrypt --mode ecb --allow-ecb --key work/key.bin --in work/plain.bin --out work/ecb.bin

# Known Answer Tests (9/9 NIST SP 800-38A, GCM, CCM vectors)
aestool --kat kat/vectors.json

# Benchmark (example: 30 runs)
aestool bench --runs 30 --out work/benchmark.csv
```

### Optional PyQt6 GUI

```bash
python3 -m pip install PyQt6
python3 gui/aestool_gui.py
```

---

## Saved Evidence & Plots

Saved cross-OS CSVs, logs, and plots reside under lowercase `output/windows/`, `output/ubuntu/`, and `output/compare/`. Preserve lowercase casing on Linux. Regenerate plots with `scripts/plot_bench.py`.

---

## Known Limitations

- Non-AEAD modes (`ecb`, `cbc`, `ofb`, `cfb`, `ctr`, `xts`) do not provide integrity protection; prefer `gcm` or `ccm`.
- ECB leaks plaintext block patterns and is blocked above `16 KiB` by default.
- Never reuse a `(key, nonce)` pair under `ctr`, `ccm`, or `gcm`.
- Windows Clang builds compile cleanly, but runtime tests linked against prebuilt Crypto++ may be skipped due to ABI mismatch; use MSVC or MinGW-w64 GCC for runtime verification.
- Private/symmetric key files written in examples are for offline educational use only.
