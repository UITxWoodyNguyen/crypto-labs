# NT219 Crypto Labs (Labs 1–6)

Repository for six independent C++17 cryptography labs. Each lab contains its own CMake project, CLI tool(s), automated test suite, benchmark scripts, and saved platform evidence. All lab analyses are consolidated in the single master report: [docs/report.tex](docs/report.tex) ([docs/NT219_Report.pdf](docs/NT219_Report.pdf)).

## Repository Map

| Folder | Subject | Main Executable(s) | Prebuilt Binaries | Report Chapter |
|---|---|---|---|---|
| [`lab1/`](lab1/) | AES 8 modes (ECB–GCM) with Crypto++ | `aestool` | Windows + Ubuntu | Chapter 1 |
| [`lab2/`](lab2/) | Pure C++17 AES-128 in CTR mode | `aestool` | Windows + Ubuntu | Chapter 2 |
| [`lab3/`](lab3/) | RSA-OAEP & Hybrid AES-256-GCM | `rsatool` | Windows + Ubuntu | Chapter 3 |
| [`lab4/`](lab4/) | SHA-2/SHA-3/SHAKE, X.509 PKI, Apache TLS 1.3, Length Extension & MD5 Collision | `hashtool`, `length_extension_demo` | Windows + Ubuntu | Chapter 4 |
| [`lab5/`](lab5/) | Classical digital signatures (ECDSA P-256/P-384 RFC 6979 & RSA-PSS-3072) | `sigtool`, `sigbench` | Windows + Ubuntu | Chapter 5 |
| [`lab6/`](lab6/) | Post-Quantum Cryptography (ML-DSA FIPS 204, ML-KEM FIPS 203 & PQ JSON Certs) | `pqtool`, `pqbench` | Windows + Ubuntu | Chapter 6 |
| [`cmake/`](cmake/) | Shared CMake finder for Crypto++ (`FindCryptoPP.cmake`) | — | — | — |
| [`docs/`](docs/) | Consolidated LaTeX report (`report.tex`), compiled PDF, and figure assets (`image/lab1`–`lab6`) | — | — | [`docs/report.tex`](docs/report.tex) |

> Lab 1 uses lowercase `output/`; Labs 2–6 use uppercase `Output/`; Lab 3 uses capitalized `Release/` while Labs 1–2 and 4–6 use lowercase `release/`. Preserve exact directory casing on Linux.

## Requirements and Dependencies

- **Build system & standard:** CMake `>= 3.20` and a C++17 compiler.
- **Windows 10:** x64 MSVC (`/MT`), MinGW-w64 GCC, or MSYS2 Clang.
- **Ubuntu 26.04.1 LTS:** GCC or Clang with matching compiler-built dependencies.
- **Unit testing:** Catch2 v3 (discovered locally or fetched via `FetchContent` on first configure).
- **Plotting (optional):** Python 3.9+ with `numpy`, `pandas`, `matplotlib` (and `scipy` where used).

| Lab | Required Libraries | Notes |
|---|---|---|
| 1 | Crypto++ 8.9.0, OpenSSL 4.0.2 (baseline), Catch2 v3 | Crypto++ 8.9+ for all AES primitives; optional PyQt6 GUI |
| 2 | OpenSSL 4.0.2 (ref only), Catch2 v3 | Pure C++17 AES-128-CTR; OpenSSL used only for cross-validation & benchmark baseline |
| 3 | Crypto++ 8.9.0, OpenSSL 4.0.2, Catch2 v3 | OpenSSL 4.0.2 EVP for RSA-OAEP + AES-256-GCM |
| 4 | Crypto++ 8.9.0, OpenSSL 4.0.2, Catch2 v3 | OpenSSL EVP + self-written `src/json.hpp`; optional Apache 2.4 & `hashclash` |
| 5 | Crypto++ 8.9.0, OpenSSL 4.0.2, Catch2 v3, `nlohmann-json` (`>= 3.9`) | Crypto++ 8.9.0 (ECDSA RFC 6979) + OpenSSL 4.0.2 EVP (RSA-PSS, PKCS#8/SPKI) |
| 6 | OpenSSL 4.0.2 (`>= 3.5` required), Catch2 v3 | Native PQC OpenSSL EVP + self-written `include/pq/json.hpp` (no Crypto++) |

Configured dependency roots:

```text
Windows Crypto++: D:/UIT/NT219/libs/cryptopp
Windows OpenSSL:  D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}
Ubuntu Crypto++:  ~/Desktop/nt219lib/cryptopp/{gcc,clang}
Ubuntu OpenSSL:   ~/Desktop/nt219lib/openssl/{gcc,clang}   (system OpenSSL >= 3.5 supported in Lab 6)
```

## Build

Run each command from the corresponding lab folder. Helper scripts configure Release builds, compile, and run CTest; they do **not** run timed benchmarks.

### Windows 10

Run MSVC commands from an **x64 Visual Studio Developer Command Prompt**. MinGW/Clang builds require `C:\msys64\mingw64\bin` on `PATH`.

| Lab | MSVC | MinGW-w64 GCC | Clang |
|---|---|---|---|
| 1 | `scripts\build_windows.bat msvc` | `scripts\build_windows.bat gcc` | `scripts\build_windows.bat clang` |
| 2 | `scripts\build_windows.bat msvc` | `scripts\build_windows.bat gcc` | `scripts\build_windows.bat clang` |
| 3 | `scripts\build_windows_msvc.bat` | `scripts\build_windows_mingw.bat` | — |
| 4 | `cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release` then `--build --config Release` | `-G "MinGW Makefiles"` in `build_windows_gcc` | — |
| 5 | `scripts\build_windows.bat msvc` | `scripts\build_windows.bat gcc` | `scripts\build_windows.bat clang` (compile only; skips Crypto++ Clang ABI runtime tests) |
| 6 | `scripts\build_windows.bat msvc` | `scripts\build_windows.bat gcc` | `scripts\build_windows.bat clang` (runs full CTest) |

### Ubuntu 26.04.1 LTS

| Lab | GCC | Clang |
|---|---|---|
| 1 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |
| 2 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |
| 3 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |
| 4 | `cmake -S . -B build_ubuntu_gcc -DCMAKE_BUILD_TYPE=Release && cmake --build build_ubuntu_gcc --parallel` | same with `build_ubuntu_clang -DCMAKE_CXX_COMPILER=clang++` |
| 5 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |
| 6 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |

### Build Outputs

| Lab | Windows MSVC Binary | Ubuntu GCC Binary |
|---|---|---|
| 1 | `build_windows_msvc\Release\aestool.exe` | `build_ubuntu_gcc/aestool` |
| 2 | `build_windows_msvc\Release\aestool.exe` | `build_ubuntu_gcc/aestool` |
| 3 | `build_windows_msvc\Release\rsatool.exe` | `build_ubuntu_gcc/rsatool` |
| 4 | `build_windows_msvc\Release\hashtool.exe`, `length_extension_demo.exe` | `build_ubuntu_gcc/hashtool`, `length_extension_demo` |
| 5 | `build_windows_msvc\Release\sigtool.exe`, `sigbench.exe` | `build_ubuntu_gcc/sigtool`, `sigbench` |
| 6 | `build_windows_msvc\Release\pqtool.exe`, `pqbench.exe` | `build_ubuntu_gcc/pqtool`, `pqbench` |

### Prebuilt Release Binaries

| Lab | Windows Release Binaries | Ubuntu Release Binaries |
|---|---|---|
| 1 | `lab1/release/windows/aestool_msvc.exe` | `lab1/release/ubuntu/aestool_gcc` |
| 2 | `lab2/release/windows/aestool_msvc.exe` | `lab2/release/ubuntu/aestool_gcc` |
| 3 | `lab3/Release/windows/rsatool.exe` | `lab3/Release/ubuntu/rsatool` |
| 4 | `lab4/release/windows/{hashtool.exe,length_extension_demo.exe}` | `lab4/release/ubuntu/{hashtool,length_extension_demo}` |
| 5 | `lab5/release/windows/{sigtool.exe,sigbench.exe,sig_tests.exe}` | `lab5/release/ubuntu/{sigtool,sigbench,sig_tests}` |
| 6 | `lab6/release/windows/{pqtool.exe,pqbench.exe,pq_tests.exe}` | `lab6/release/ubuntu/{pqtool,pqbench,pq_tests}` |

## Tests and Known-Answer Tests (KATs)

```bash
# Ubuntu
ctest --test-dir build_ubuntu_gcc --output-on-failure

# Windows MSVC (multi-config)
ctest --test-dir build_windows_msvc -C Release --output-on-failure
```

| Lab | CTest Coverage | Direct KAT Command |
|---|---|---|
| 1 | Unit tests, 9/9 NIST KAT, CLI negative tests | `aestool --kat kat/vectors.json` |
| 2 | 24/24 Catch2, 21/21 NIST KAT, CLI E2E, OpenSSL cross-val | `aestool --kat kat/vectors.json` |
| 3 | 26/26 Catch2 & negative tests, 9/9 KAT | `rsatool --kat tests/vectors/rsa_oaep_vectors.json` |
| 4 | 46/46 Catch2, 82/82 NIST hash KAT | `hashtool --kat tests/vectors/nist_hash_vectors.json` |
| 5 | 17/17 Catch2, CLI E2E, 53/53 KAT | `sigtool --kat kat/vectors.json` |
| 6 | 19/19 Catch2, `formula-demo` parity, 51/51 KAT | `pqtool --kat kat/vectors.json` |

## CLI Quick Start

Pass `--help` to any executable for complete options. Create a temporary `work/` folder first.

```bash
# Lab 1 (AES-GCM via Crypto++)
aestool keygen --bits 256 --out work/key.bin
aestool encrypt --mode gcm --aead --key work/key.bin --in work/plain.bin --out work/cipher.bin --meta work/cipher.json
aestool decrypt --mode gcm --aead --key work/key.bin --in work/cipher.bin --out work/recovered.bin --meta work/cipher.json

# Lab 2 (Pure C++17 AES-128-CTR)
aestool keygen --out work/key.bin
aestool encrypt --key work/key.bin --in work/plain.bin --out work/cipher.bin
aestool decrypt --key work/key.bin --in work/cipher.bin --out work/recovered.bin

# Lab 3 (RSA-OAEP + Hybrid AES-256-GCM)
rsatool keygen --bits 3072 --pub work/public.pem --priv work/private.pem
rsatool encrypt --pub work/public.pem --in work/plain.bin --out work/cipher.bin
rsatool decrypt --priv work/private.pem --in work/cipher.bin --out work/recovered.bin

# Lab 4 (SHA-2/SHA-3/SHAKE & X.509)
hashtool hash --algo sha256 --text "NT219"
hashtool hash --algo shake256 --text "NT219" --outlen 32
hashtool cert-verify --cert server.crt --issuer ca.crt
length_extension_demo selftest --out-dir work/lenext

# Lab 5 (ECDSA RFC 6979 & RSA-PSS-3072)
sigtool keygen --algo ecdsa-p256 --priv work/ec.priv.pem --pub work/ec.pub.pem
sigtool sign --algo ecdsa-p256 --priv work/ec.priv.pem --text "NT219" --out work/msg.sig
sigtool verify --algo ecdsa-p256 --pub work/ec.pub.pem --text "NT219" --sig work/msg.sig

# Lab 6 (ML-DSA, ML-KEM & PQ Certificates)
pqtool keygen --algo mldsa-44 --priv work/ca.priv.pem --pub work/ca.pub.pem
pqtool sign --algo mldsa-44 --priv work/ca.priv.pem --text "NT219" --out work/pq.sig
pqtool verify --algo mldsa-44 --pub work/ca.pub.pem --text "NT219" --sig work/pq.sig
```

## Benchmarks and Saved Evidence

All timed benchmarks use `30 <= N <= 100`, `1–2 s` warm-up, deterministic `xorshift64` (`0x9e3779b97f4a7c15`) payloads, and 95% Student-t CI plots.

| Lab | Guide | Saved Evidence Directory |
|---|---|---|
| 1 | [`lab1/README.md`](lab1/README.md) | `lab1/output/{windows,ubuntu,compare}/` |
| 2 | [`lab2/README.md`](lab2/README.md) | `lab2/Output/{windows,ubuntu,compare_v2}/` (v1 preserved in `compare/`) |
| 3 | [`lab3/README.md`](lab3/README.md) | `lab3/Output/{windows,ubuntu}/` |
| 4 | [`lab4/README.md`](lab4/README.md) | `lab4/Output/{windows,ubuntu}/` |
| 5 | [`lab5/README.md`](lab5/README.md) | `lab5/Output/{windows,ubuntu,compare}/` |
| 6 | [`lab6/README.md`](lab6/README.md) | `lab6/Output/{windows,ubuntu,compare}/` |

## Deliverables Overview

- Source code, CMake build files, helper build/benchmark scripts, KAT vectors, and Catch2 unit tests across `lab1/`–`lab6/`.
- Consolidated academic report covering Labs 1–6, security analyses, cross-OS plots, and academic integrity statement in [`docs/report.tex`](docs/report.tex) and [`docs/NT219_Report.pdf`](docs/NT219_Report.pdf).
- Complete prebuilt Windows and Ubuntu release binaries across all 6 labs under `lab{1,2,4,5,6}/release/{windows,ubuntu}/` and `lab3/Release/{windows,ubuntu}/` (see table above).

## Known Limitations

- Windows Clang builds for Lab 5 (and Lab 1/2 Crypto++-linked tests) compile cleanly but skip runtime Crypto++ CTest execution due to the prebuilt `libcryptopp.a` ABI mismatch; use MSVC or MinGW-w64 GCC for runtime verification.
- Recompile `docs/NT219_Report.pdf` from the latest `docs/report.tex` (e.g., on Overleaf) when exporting the final submission archive.
- All keys, certificates, and attack demos in this repository are strictly for offline academic testing.

## Lab READMEs

- [Lab 1](lab1/README.md) · [Lab 2](lab2/README.md) · [Lab 3](lab3/README.md) · [Lab 4](lab4/README.md) · [Lab 5](lab5/README.md) · [Lab 6](lab6/README.md)
