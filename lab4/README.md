# Lab 4 — hash functions, certificate verification, and length extension

This C++17 lab builds two executables:

- `hashtool`: SHA-2, SHA-3, SHAKE, NIST KAT, X.509 certificate verification,
  deterministic benchmark data generation (`gen-data`), and adaptive-block hash benchmarks.
- `length_extension_demo`: an offline demonstration of SHA-256 length extension
  against the intentionally naive `SHA256(key || message)` construction.

The repository-wide dependency paths, build matrix, and evidence-reading guide
are in the [root README](../README.md). For step-by-step execution, benchmark,
PKI/TLS, and attack instructions on both Windows and Ubuntu, see
[guide.md](guide.md).

## Build

There is no Lab 4 build helper. Configure, build, and test with CMake from
`lab4/`:

Windows MSVC:

```bat
cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_msvc --config Release
ctest --test-dir build_windows_msvc -C Release --output-on-failure
```

Ubuntu GCC:

```bash
cmake -S . -B build_ubuntu_gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_gcc --parallel
ctest --test-dir build_ubuntu_gcc --output-on-failure
```

For Ubuntu Clang, use `build_ubuntu_clang` and add
`-DCMAKE_CXX_COMPILER=clang++` to the configure command. Catch2 3 is resolved
from the installation or fetched by CMake on first configure.

## `hashtool` CLI

```text
hashtool hash --algo sha256 (--in FILE | --text "...") [--out FILE]
hashtool hash --algo shake256 (--in FILE | --text "...") --outlen N
hashtool cert-verify --cert FILE [--issuer FILE] [--out report.json]
hashtool gen-data --size 1048576 --out 1MB.bin [--seed 0x9e3779b97f4a7c15]
hashtool bench --algo sha256 --in FILE [--io stream|mmap] [--runs 30] [--ops-per-block N] [--data-seed HEX] [--csv FILE]
hashtool --kat tests/vectors/nist_hash_vectors.json
hashtool --list-algos
```

Use `hashtool --help` for encodings, legacy-algorithm controls, and exit codes.
SHAKE requires `--outlen`; MD5 and SHA-1 require explicit legacy permission
and are included only for educational attack demonstrations.

## Length-extension self-test

The self-test creates its own random test key and writes demonstration
artifacts. It does not contact Apache or any network service:

```text
length_extension_demo selftest --out-dir Output/windows/attacks/length_extension
```

Use the corresponding platform binary and a platform-specific output
directory. The configured Apache/TLS task is separate from this offline
demonstration.

## Tests and result handling

`ctest` runs the Catch2 unit tests and the NIST hash KAT. The comprehensive
`scripts/run_tests_and_bench.bat` and
`scripts/run_tests_and_bench.sh` scripts are evidence-generation runners, not
build helpers. They run tests, negative cases, optional demos, and benchmarks;
they write under `Output/<OS>/` and replace some existing logs and CSV files.
Set `OS_DIR` to a new directory before running if you need to preserve the
current evidence.

The current saved evidence is under `Output/windows/` and `Output/ubuntu/`,
including `test_results/`, `attacks/`, and `benchmarks/`. The full Lab 4
technical report is in [docs/report.md](docs/report.md), and the cross-OS
execution & benchmarking runbook is in [guide.md](guide.md). To regenerate the
statistical summary CSVs and 95% Student-t CI plots from the CSV outputs, run:

```bash
python scripts/plot_bench.py --out-dir Output/windows/benchmarks --sync-docs-images ../docs/image/lab4
```
