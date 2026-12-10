# Lab 5 — Classical Digital Signatures (ECDSA, RSA-PSS)

`sigtool` is a C++17 command-line tool for generating keys and producing/verifying **detached signatures** with ECDSA (`ecdsa-p256`, `ecdsa-p384`; deterministic RFC 6979 nonces) and RSA-PSS-3072 (`rsa-pss-3072`, SHA-256/SHA-384, MGF1, `salt = hashLen`, `e = 65537`). `sigbench` is its standardized benchmark engine; `scripts/plot_bench.py` and `benchmark/lab5_benchmark.ipynb` compute statistics (Mean, Median, SD, 95% Student-t CI) and plots under `Output/`.

> Educational code. Keys committed to the repo or KAT files are test keys only. Step-by-step build, testing, and cross-OS benchmark instructions are in [`guide.md`](guide.md).

## Features

- ECDSA P-256 (required) and P-384 (+5 bonus), deterministic nonces (Crypto++ `ECDSA_RFC6979`)
- RSA-PSS: 3072-bit modulus, `e = 65537`, SHA-256 (optional SHA-384), MGF1, `salt = hashLen` random salt per signature (OpenSSL EVP)
- Keys: PKCS#8 / SPKI in PEM or DER with strict validation; signatures: raw / DER / hex / base64
- Fail-closed errors with stable exit codes, `batch-verify` (multi-threaded), `--kat` runner with JSON vectors, `--key` alias compatibility alongside `--priv`/`--pub`
- Catch2 unit tests + KAT + end-to-end CLI tests (`ctest`), standardized `scripts/bench.{bat,sh}`, `scripts/plot_bench.py`, and bonus formula-level implementation (`formula-demo`)

## Dependencies

| Component | Version | Notes |
|---|---|---|
| CMake | ≥ 3.20 | out-of-source build (`build_<os>_<compiler>/`) |
| C++ compiler | C++17: MSVC / MinGW-w64 GCC / Clang / Ubuntu GCC & Clang | |
| OpenSSL | ≥ 3.0 (tested with 3.5.5 & 4.0.2) | keys, PEM/DER, RSA-PSS (`D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}` on Windows; `~/Desktop/nt219lib/openssl/{gcc,clang}` or `libssl-dev` on Ubuntu) |
| Crypto++ | ≥ 8.0 (tested with 8.9.0) | ECDSA + RFC 6979 (`D:/UIT/NT219/libs/cryptopp` on Windows; `~/Desktop/nt219lib/cryptopp` or `libcrypto++-dev` on Ubuntu) |
| nlohmann-json | ≥ 3.9 | auto-fetched (`v3.11.3`) if missing |
| Catch2 | v3 | auto-fetched (`v3.5.3`) if missing |
| Python (plots/notebook) | ≥ 3.9 | `pip install -r benchmark/requirements.txt` (`numpy`, `pandas`, `matplotlib`, `scipy`) |

## Build & Test

Run from `lab5/`:

**Windows (MSVC, MinGW GCC, or Clang)**
```bat
scripts\build_windows.bat msvc
scripts\build_windows.bat gcc
scripts\build_windows.bat clang
```
Binaries: `build_windows_msvc\Release\{sigtool,sigbench}.exe`, `build_windows_gcc\{sigtool,sigbench}.exe`, `build_windows_clang\{sigtool,sigbench}.exe`.

**Ubuntu LTS (GCC or Clang)**
```bash
bash scripts/build_linux.sh gcc            # or add --install-deps on a fresh machine
bash scripts/build_linux.sh clang
```
Binaries: `build_ubuntu_gcc/{sigtool,sigbench}` and `build_ubuntu_clang/{sigtool,sigbench}`.

## Quick start

```console
$ sigtool keygen --algo ecdsa-p256 --pub pub.pem --priv priv.pem
$ sigtool sign   --algo ecdsa-p256 --priv priv.pem --text "hello" --out sig.bin
$ sigtool verify --algo ecdsa-p256 --pub pub.pem --sig sig.bin --text "hello"
OK: signature is valid
$ sigtool verify --algo ecdsa-p256 --pub pub.pem --sig sig.bin --text "hellp"; echo $?
FAIL: signature verification failed
1
$ sigtool sign --algo rsa-pss-3072 --priv rsa.priv.pem --in msg.bin --encode base64
```

## Benchmarks & Plots

> Build scripts only compile and run CTest; run benchmarks manually following [`guide.md`](guide.md).

```bat
REM Windows
scripts\bench.bat msvc
python scripts\plot_bench.py
```

```bash
# Ubuntu
bash scripts/bench.sh gcc
python3 scripts/plot_bench.py
```

Outputs are stored cleanly under `Output/windows/`, `Output/ubuntu/`, and `Output/compare/` (when both OS results exist).

## Known limitations

- Private keys are stored unencrypted (encrypted PEM is rejected, never prompts); file mode `0600` is enforced on POSIX only.
- ECDSA signatures are not low-s normalised (malleable `(r, n−s)`); DER parsing is strict, raw parsing fixed-width.
- P-256 accepts only SHA-256; public points must be uncompressed internally.
- `formula-demo` code is variable-time and educational only; RSA exponentiation takes several seconds.
- On Windows Clang, `sig_core`, `sigtool.exe`, and `sigbench.exe` compile and link cleanly, while runtime tests/KATs are skipped due to a prebuilt Windows-Clang `libcryptopp.a` ABI incompatibility (use `msvc` or `gcc` to run CTest/KAT/benchmarks).
