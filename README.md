# NT219 Crypto Labs (Labs 1–4)

Repository for four independent C++17 cryptography labs. Each lab has its own
CMake project, executable, tests, report, and platform-specific result folder.
The authoritative build and usage guide is this file; lab-specific notes are
linked below.

## Repository map

| Folder | Subject | Main executable(s) | Report |
|---|---|---|---|
| [`lab1/`](lab1/) | AES modes using Crypto++ | `aestool` | [`lab1/docs/lab1-main-report.md`](lab1/docs/lab1-main-report.md) |
| [`lab2/`](lab2/) | Pure C++ AES-128 in CTR mode | `aestool` | [`lab2/docs/report.md`](lab2/docs/report.md) |
| [`lab3/`](lab3/) | RSA-OAEP and hybrid AES-256-GCM | `rsatool` | [`lab3/docs/report.md`](lab3/docs/report.md) |
| [`lab4/`](lab4/) | SHA-2/SHA-3/SHAKE, X.509 verification, length-extension demo | `hashtool`, `length_extension_demo` | Lab 4 evidence is in `lab4/Output/`; there is currently no narrative report under `lab4/docs/`. |
| [`cmake/`](cmake/) | Shared CMake finder for Crypto++ | — | — |

> Lab 1 uses the lowercase `output/` directory. Labs 2–4 use uppercase
> `Output/`; preserve this case when working on Linux.

## Requirements and dependencies

- CMake 3.20 or newer and a C++17 compiler.
- Windows: x64 MSVC, MinGW-w64 GCC, or the configured Clang toolchain.
- Ubuntu: GCC or Clang, plus the matching compiler-built dependencies below.
- Catch2 3 is used by the test suites. CMake downloads it with FetchContent
  when it is not already available, so the first configure may need network
  access.

| Lab | Required libraries |
|---|---|
| 1 | Crypto++, OpenSSL, Catch2 |
| 2 | OpenSSL, Catch2 |
| 3 | Crypto++, OpenSSL, Catch2 |
| 4 | Crypto++, OpenSSL, Catch2 |

The dependency roots currently configured by the project are:

```text
Windows Crypto++: D:/UIT/NT219/libs/cryptopp
Windows OpenSSL:  D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}
Ubuntu Crypto++:  ~/Desktop/nt219lib/cryptopp/{gcc,clang}
Ubuntu OpenSSL:   ~/Desktop/nt219lib/openssl/{gcc,clang}
```

`cmake/FindCryptoPP.cmake` selects the library folder for the active compiler.
Labs 1–4 select their OpenSSL root in their `CMakeLists.txt`; update those
configured paths if the libraries are installed elsewhere. Tests are enabled
by default (`BUILD_TESTS=ON`).

## Build

Run each command from the corresponding lab folder. The helper scripts configure
Release builds, compile, and run CTest; they do not run performance benchmarks.

### Windows

Run MSVC commands from an x64 Visual Studio Developer Command Prompt or
Developer PowerShell. MinGW/Clang commands require the configured toolchain on
`PATH`.

| Lab | MSVC | MinGW-w64 GCC | Clang |
|---|---|---|---|
| 1 | `scripts\build_windows.bat msvc` | `scripts\build_windows.bat gcc` | `scripts\build_windows.bat clang` |
| 2 | `scripts\build_windows.bat msvc` | `scripts\build_windows.bat gcc` | `scripts\build_windows.bat clang` |
| 3 | `scripts\build_windows_msvc.bat` | `scripts\build_windows_mingw.bat` | — |
| 4 | See manual CMake commands below | — | — |

Lab 1 and Lab 2 use `build_windows_<compiler>`; Lab 3 uses
`build_windows_msvc` or `build_windows_gcc`. For example:

```bat
cd lab1
scripts\build_windows.bat msvc
```

Lab 4 manual MSVC build:

```bat
cd lab4
cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_msvc --config Release
ctest --test-dir build_windows_msvc -C Release --output-on-failure
```

### Ubuntu

Run these commands from the corresponding lab folder:

| Lab | GCC | Clang |
|---|---|---|
| 1 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |
| 2 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |
| 3 | `bash scripts/build_linux.sh gcc` | `bash scripts/build_linux.sh clang` |
| 4 | See manual CMake commands below | See manual CMake commands below |

Example:

```bash
cd lab3
bash scripts/build_linux.sh gcc
```

Lab 4 manual Ubuntu build:

```bash
cd lab4
cmake -S . -B build_ubuntu_gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_gcc --parallel
ctest --test-dir build_ubuntu_gcc --output-on-failure
```

For Clang, use `build_ubuntu_clang` and add
`-DCMAKE_CXX_COMPILER=clang++` to the configure command.

### Build directories and binaries

| Lab | Windows MSVC binary | Ubuntu GCC binary |
|---|---|---|
| 1 | `build_windows_msvc\Release\aestool.exe` | `build_ubuntu_gcc/aestool` |
| 2 | `build_windows_msvc\Release\aestool.exe` | `build_ubuntu_gcc/aestool` |
| 3 | `build_windows_msvc\Release\rsatool.exe` | `build_ubuntu_gcc/rsatool` |
| 4 | `build_windows_msvc\Release\hashtool.exe` | `build_ubuntu_gcc/hashtool` |

Lab 4 also builds `length_extension_demo` beside `hashtool`.
Single-configuration generators may place the executable directly in the
build directory.

## Tests and known-answer tests

CTest runs the registered unit, CLI, and KAT tests:

```bash
ctest --test-dir build_ubuntu_gcc --output-on-failure
```

On Windows MSVC, add `-C Release`:

```bat
ctest --test-dir build_windows_msvc -C Release --output-on-failure
```

The individual test/KAT entry points are:

| Lab | CTest coverage | Direct KAT command |
|---|---|---|
| 1 | Unit tests, NIST KAT, CLI negative tests | `aestool --kat kat/vectors.json` |
| 2 | Unit tests, KAT, CLI end-to-end | `aestool --kat kat/vectors.json` |
| 3 | RSA unit/negative tests and KAT | `rsatool --kat tests/vectors/rsa_oaep_vectors.json` |
| 4 | Catch2 unit tests and NIST hash KAT | `hashtool --kat tests/vectors/nist_hash_vectors.json` |

Lab 2 currently skips registered CTest cases on Windows Clang because the
configured dependency libraries have a GCC ABI; use MSVC or MinGW/GCC when
you need the unit-test evidence for that lab.

Use the binary from that lab's build directory. Lab 4's full
`scripts/run_tests_and_bench.*` runners are evidence-generation scripts, not
build scripts: they write under `Output/<OS>/` and replace some logs/CSV files.
Choose a separate `OS_DIR` if you need to preserve the checked-in evidence.

## CLI quick start

Use `--help` for complete options. Create a temporary working directory before
running examples that write files. The executable names below are placeholders:
invoke the binary path from the build table (or add that directory to `PATH`).

### Lab 1 — AES modes

```bash
aestool keygen --bits 256 --out work/key.bin
aestool encrypt --mode gcm --aead --key work/key.bin \
  --in work/plain.bin --out work/cipher.bin --meta work/cipher.json
aestool decrypt --mode gcm --aead --key work/key.bin \
  --in work/cipher.bin --out work/recovered.bin --meta work/cipher.json
```

The tool supports ECB, CBC, OFB, CFB, CTR, XTS, CCM, and GCM; consult
`aestool --help` for key/IV, AAD, tag, and output-encoding options.

### Lab 2 — pure AES-128-CTR

```bash
aestool keygen --out work/key.bin
aestool encrypt --key work/key.bin --in work/plain.bin --out work/cipher.bin
aestool decrypt --key work/key.bin --in work/cipher.bin --out work/recovered.bin
```

When encryption creates a random IV, it stores it in the ciphertext's `.iv`
sidecar; decryption reads that sidecar by default. CTR provides confidentiality
but not authentication or tamper detection.

### Lab 3 — RSA-OAEP / hybrid encryption

```bash
rsatool keygen --bits 3072 --pub work/public.pem --priv work/private.pem
rsatool encrypt --pub work/public.pem --in work/plain.bin --out work/cipher.bin
rsatool decrypt --priv work/private.pem --in work/cipher.bin --out work/recovered.bin
```

Small messages use RSA-OAEP directly; larger messages are automatically
encrypted as an AES-256-GCM envelope. `rsatool --help` lists supported key
sizes, labels, encodings, and benchmark options.

### Lab 4 — hashes, certificates, and offline attack demonstration

```bash
hashtool hash --algo sha256 --text "NT219"
hashtool hash --algo shake256 --text "NT219" --outlen 32
hashtool cert-verify --cert server.crt --issuer ca.crt
length_extension_demo selftest --out-dir Output/windows/attacks/length_extension
```

The length-extension demo is an offline educational self-test using a random
test key. It is separate from the Apache/TLS setup. MD5/SHA-1 are restricted to
explicit legacy/attack demonstrations; do not use them for new security work.

## Benchmarks

Benchmarks are separate from builds and can take a long time. Use the
per-executable `--help` for options and write new runs to a new file rather than
overwriting existing evidence:

```bash
aestool bench --runs 30 --out Output/ubuntu/new-benchmark.csv
rsatool bench --what all --bits both --runs 30 --csv Output/ubuntu/new-rsa.csv
hashtool bench --algo sha256 --in work/sample.bin --runs 30 \
  --warmup-sec 2 --csv Output/ubuntu/new-hash.csv
```

Lab 2's `scripts/bench.*`, Lab 3's `scripts/bench.*`, and Lab 4's
`scripts/run_tests_and_bench.*` write to their configured result directories;
check the destination first if existing results must be retained.

## Reports and interpreting results

| Lab | Narrative analysis | Existing machine-readable/log evidence |
|---|---|---|
| 1 | [`lab1/docs/lab1-main-report.md`](lab1/docs/lab1-main-report.md) | `lab1/output/<windows\|ubuntu>/` — CTest/KAT logs, negative cases, benchmark CSVs |
| 2 | [`lab2/docs/report.md`](lab2/docs/report.md) | `lab2/Output/<windows\|ubuntu>/` — KAT, cross-validation, benchmark CSVs, demos |
| 3 | [`lab3/docs/report.md`](lab3/docs/report.md) | `lab3/Output/<windows\|ubuntu>/` — logs, summaries, CLI/KAT CSVs, benchmark CSVs |
| 4 | No narrative report is currently present under `lab4/docs/` | `lab4/Output/<windows\|ubuntu>/` — KAT/test logs, negative cases, attack artifacts, benchmark CSVs, TLS evidence |

Read each report's test/verification section before its benchmark discussion.
For raw benchmark data, check the CSV headers for algorithm, operation, input
size, compiler/platform labels, units, and run count; use the corresponding
summary/analysis files for aggregates and confidence intervals. Existing
`output/`/`Output/` files are saved run evidence and are not refreshed by this
README or by the build-only workflow.

## Lab-specific READMEs

- [Lab 1](lab1/README.md)
- [Lab 2](lab2/README.md)
- [Lab 3](lab3/README.md)
- [Lab 4](lab4/README.md)
