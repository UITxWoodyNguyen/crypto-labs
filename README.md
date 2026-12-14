# NT219 Crypto Labs (Labs 1–6)

Repository for six independent C++17 cryptography labs. Each lab has its own CMake project, CLI tool(s), automated test suite, markdown report, and platform-specific result directory. Master synthesis report: [docs/report.tex](docs/report.tex) ([docs/NT219_Report.pdf](docs/NT219_Report.pdf)).

## Repository map

| Folder | Subject | Main executable(s) | Narrative Report |
|---|---|---|---|
| [`lab1/`](lab1/) | AES 8 modes (ECB–GCM) using Crypto++ | `aestool` | [`lab1/docs/lab1-main-report.md`](lab1/docs/lab1-main-report.md) |
| [`lab2/`](lab2/) | Pure C++17 AES-128 in CTR mode | `aestool` | [`lab2/docs/report.md`](lab2/docs/report.md) |
| [`lab3/`](lab3/) | RSA-OAEP and hybrid AES-256-GCM | `rsatool` | [`lab3/docs/report.md`](lab3/docs/report.md) |
| [`lab4/`](lab4/) | SHA-2/SHA-3/SHAKE, X.509 PKI, Apache TLS, Length Extension & MD5 Collision | `hashtool`, `length_extension_demo` | [`lab4/docs/report.md`](lab4/docs/report.md) |
| [`lab5/`](lab5/) | Classical digital signatures (ECDSA P-256/P-384 RFC 6979 & RSA-PSS-3072) | `sigtool`, `sigbench` | [`lab5/docs/report.md`](lab5/docs/report.md) |
| [`lab6/`](lab6/) | Post-Quantum Cryptography (ML-DSA FIPS 204, ML-KEM FIPS 203 & PQ JSON Certs) | `pqtool`, `pqbench` | [`lab6/docs/report.md`](lab6/docs/report.md) |
| [`cmake/`](cmake/) | Shared CMake finder for Crypto++ (`FindCryptoPP.cmake`) | — | — |
| [`docs/`](docs/) | Consolidated LaTeX report (`report.tex`), compiled PDF, and figure assets (`image/lab1`–`lab6`) | — | [`docs/report.tex`](docs/report.tex) |

> Lab 1 uses lowercase `output/`; Labs 2–6 use uppercase `Output/` (`lab2` and `lab3` also ship `release/`/`Release/` binaries). Preserve exact directory casing on Linux.

## Requirements and dependencies

- CMake 3.20 or newer and a C++17 compiler.
- Windows: x64 MSVC (`/MT`), MinGW-w64 GCC, or MSYS2 Clang.
- Ubuntu: GCC or Clang, plus matching compiler-built dependencies.
- Catch2 3 is used by unit test suites (discovered locally or downloaded with `FetchContent` on first configure).

| Lab | Required libraries | Notes |
|---|---|---|
| 1 | Crypto++, OpenSSL, Catch2 | Crypto++ 8.9+ for AES primitives |
| 2 | OpenSSL, Catch2 | Pure C++17 AES-128-CTR; OpenSSL used only for cross-validation & benchmark baseline |
| 3 | Crypto++, OpenSSL, Catch2 | OpenSSL 4.0.2 / 3.x EVP for RSA-OAEP + AES-256-GCM |
| 4 | Crypto++, OpenSSL, Catch2 | OpenSSL EVP + self-written `src/json.hpp` |
| 5 | Crypto++, OpenSSL, Catch2, `nlohmann-json` | Crypto++ 8.9 (ECDSA RFC 6979) + OpenSSL EVP (RSA-PSS, PKCS#8/SPKI) |
| 6 | OpenSSL (`>= 3.5`), Catch2 | Native PQC OpenSSL (`4.0.2` Win / `3.5.5+` Ubuntu) + self-written `include/pq/json.hpp` (no Crypto++) |

Configured dependency roots:

```text
Windows Crypto++: D:/UIT/NT219/libs/cryptopp
Windows OpenSSL:  D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}
Ubuntu Crypto++:  ~/Desktop/nt219lib/cryptopp/{gcc,clang}
Ubuntu OpenSSL:   ~/Desktop/nt219lib/openssl/{gcc,clang}   (Lab 6 supports system OpenSSL >= 3.5 as well)
```

## Build

Run each command from the corresponding lab folder. Helper scripts configure Release builds, compile, and run CTest; they do not execute timed benchmarks.

### Windows

Run MSVC commands from an **x64 Visual Studio Developer Command Prompt**. MinGW/Clang builds require `C:\msys64\mingw64\bin` on `PATH`.

| Lab | MSVC | MinGW-w64 GCC | Clang |
|---|---|---|---|
| 1 | `scripts\build_windows.bat msvc` | `scripts\build_windows.bat gcc` | `scripts\build_windows.bat clang` |
| 2 | `scripts\build_windows.bat msvc` | `scripts\build_windows.bat gcc` | `scripts\build_windows.bat clang` |
| 3 | `scripts\build_windows_msvc.bat` | `scripts\build_windows_mingw.bat` | — |
| 4 | Manual CMake commands (`cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release`) | — | — |
| 5 | `scripts\build_windows.bat msvc` | `scripts\build_windows.bat gcc` | `scripts\build_windows.bat clang` (compile only; skips runtime Crypto++ Clang ABI issue) |
| 6 | `scripts\build_windows.bat msvc` | `scripts\build_windows.bat gcc` | `scripts\build_windows.bat clang` (runs full CTest) |

### Ubuntu

| Lab | GCC | Clang |
|---|---|---|
| 1 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |
| 2 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |
| 3 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |
| 4 | `cmake -S . -B build_ubuntu_gcc -DCMAKE_BUILD_TYPE=Release && cmake --build build_ubuntu_gcc --parallel` | same with `build_ubuntu_clang -DCMAKE_CXX_COMPILER=clang++` |
| 5 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |
| 6 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |

### Build directories and primary binaries

| Lab | Windows MSVC binary | Ubuntu GCC binary |
|---|---|---|
| 1 | `build_windows_msvc\Release\aestool.exe` | `build_ubuntu_gcc/aestool` |
| 2 | `build_windows_msvc\Release\aestool.exe` | `build_ubuntu_gcc/aestool` |
| 3 | `build_windows_msvc\Release\rsatool.exe` | `build_ubuntu_gcc/rsatool` |
| 4 | `build_windows_msvc\Release\hashtool.exe`, `length_extension_demo.exe` | `build_ubuntu_gcc/hashtool`, `length_extension_demo` |
| 5 | `build_windows_msvc\Release\sigtool.exe`, `sigbench.exe` | `build_ubuntu_gcc/sigtool`, `sigbench` |
| 6 | `build_windows_msvc\Release\pqtool.exe`, `pqbench.exe` | `build_ubuntu_gcc/pqtool`, `pqbench` |

## Tests and known-answer tests

CTest runs registered unit, CLI, and KAT suites:

```bash
ctest --test-dir build_ubuntu_gcc --output-on-failure
```

On Windows MSVC multi-config builds, pass `-C Release`:

```bat
ctest --test-dir build_windows_msvc -C Release --output-on-failure
```

| Lab | CTest coverage | Direct KAT command |
|---|---|---|
| 1 | Unit tests, 9/9 NIST KAT, CLI negative tests | `aestool --kat kat/vectors.json` |
| 2 | 24/24 Catch2, 21/21 NIST KAT, CLI E2E, OpenSSL cross-val | `aestool --kat kat/vectors.json` |
| 3 | 26/26 Catch2/negative CTest, 9/9 KAT | `rsatool --kat tests/vectors/rsa_oaep_vectors.json` |
| 4 | 46/46 Catch2, 82/82 NIST hash KAT | `hashtool --kat tests/vectors/nist_hash_vectors.json` |
| 5 | 17/17 Catch2, CLI E2E, 53/53 KAT | `sigtool --kat kat/vectors.json` |
| 6 | 19/19 Catch2, `formula-demo` parity, 51/51 KAT | `pqtool --kat kat/vectors.json` |

## CLI quick start

Run `--help` on any binary for full options. Use a scratch folder when generating temporary files.

```bash
# Lab 1 (AES-GCM)
aestool keygen --bits 256 --out work/key.bin
aestool encrypt --mode gcm --aead --key work/key.bin --in work/plain.bin --out work/cipher.bin --meta work/cipher.json
aestool decrypt --mode gcm --aead --key work/key.bin --in work/cipher.bin --out work/recovered.bin --meta work/cipher.json

# Lab 2 (Pure C++ AES-128-CTR)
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

## Benchmarks & saved evidence

Timed benchmarks use `N=30..100`, `1–2 s` warm-up, and deterministic `xorshift64` (`0x9e3779b97f4a7c15`) payloads. Saved cross-OS CSVs, JSONs, logs, and Student-$t$ 95% CI plots live under:

| Lab | Build & Benchmark Guide | Saved Evidence Directory |
|---|---|---|
| 1 | [`lab1/README.md`](lab1/README.md) | `lab1/output/{windows,ubuntu,compare}/` |
| 2 | [`lab2/README.md`](lab2/README.md) | `lab2/Output/{windows,ubuntu,compare_v2}/` |
| 3 | [`lab3/README.md`](lab3/README.md) | `lab3/Output/{windows,ubuntu}/` |
| 4 | [`lab4/README.md`](lab4/README.md) | `lab4/Output/{windows,ubuntu}/` |
| 5 | [`lab5/README.md`](lab5/README.md) | `lab5/Output/{windows,ubuntu,compare}/` |
| 6 | [`lab6/README.md`](lab6/README.md) | `lab6/Output/{windows,ubuntu,compare}/` |

## Lab-specific READMEs

- [Lab 1](lab1/README.md) · [Lab 2](lab2/README.md) · [Lab 3](lab3/README.md) · [Lab 4](lab4/README.md) · [Lab 5](lab5/README.md) · [Lab 6](lab6/README.md)
