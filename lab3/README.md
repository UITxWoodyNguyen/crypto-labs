# Lab 3 — RSA-OAEP and hybrid encryption

This C++17 lab provides the `rsatool` CLI for RSA-OAEP using SHA-256/MGF1 and
automatic hybrid encryption with AES-256-GCM for larger messages.

The repository-wide dependency paths, build matrix, and evidence-reading guide
are in the [root README](../README.md). For a complete step-by-step Windows +
Ubuntu execution and benchmarking runbook, see [guide.md](guide.md).

## Build

From `lab3/`:

```bat
scripts\build_windows_msvc.bat
scripts\build_windows_mingw.bat
```

```bash
bash scripts/build_linux.sh gcc
bash scripts/build_linux.sh clang
```

The helpers configure a Release build, build `rsatool`, and run CTest. The
Linux build directory is `build_ubuntu_gcc` or `build_ubuntu_clang`; Windows
uses `build_windows_msvc` or `build_windows_gcc`.

To build manually with MSVC:

```bat
cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_msvc --config Release
ctest --test-dir build_windows_msvc -C Release --output-on-failure
```

## CLI

Show all options with `rsatool --help`. The main commands are:

```text
rsatool keygen --bits 3072|4096 --pub pub.pem --priv priv.pem
rsatool encrypt (--in FILE | --text "...") --pub pub.pem [--out FILE] [--label L]
rsatool decrypt (--in FILE | --text "...") --priv priv.pem [--out FILE] [--label L]
rsatool bench   [--what rsa|hybrid|all] [--bits 3072|4096|both]
                [--runs 100] [--keygen-runs 100] [--rsa-block 100] [--hybrid-block 0]
                [--warmup 1.0] [--keygen-warmup 1.0] [--csv FILE] [--hw-json hw.json]
rsatool --kat tests/vectors/rsa_oaep_vectors.json
```

Example (create `work/` first):

```bash
rsatool keygen --bits 3072 --pub work/public.pem --priv work/private.pem
rsatool encrypt --pub work/public.pem --in work/plain.bin --out work/cipher.bin
rsatool decrypt --priv work/private.pem --in work/cipher.bin --out work/recovered.bin
```

Messages within the RSA-OAEP plaintext limit use direct RSA encryption;
larger inputs use an AES-256-GCM envelope. Decryption detects the envelope
format automatically. Keep the generated private key protected.

## Tests and evidence

```bash
ctest --test-dir build_ubuntu_gcc --output-on-failure
```

CTest discovers the Catch2 RSA/negative tests and also runs the KAT runner.
Benchmarking is separate from build and test; use `rsatool bench --help` or
`scripts/bench.sh <build-directory>` / `scripts/bench.bat <build-directory>`.
Those benchmark helpers write CSV and log files under `Output/`; use a new
destination or back up existing results before replacing them.

The detailed analysis is in [`docs/report.md`](docs/report.md), and the step-by-step
Windows + Ubuntu guide is in [`guide.md`](guide.md). To regenerate all 7 plots
with 95% Student-t CI error bars from existing benchmark CSVs, run:

```bash
python scripts/plot_bench.py --sync-docs-images ../docs/image/lab3
```

Existing run evidence is under `Output/windows/` and `Output/ubuntu/`; see the
root README for the directory map and guidance on interpreting CSV/log results.
