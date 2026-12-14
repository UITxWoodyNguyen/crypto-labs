# Lab 6: Post-Quantum Cryptography (ML-DSA & ML-KEM)

## Objective
Implement, validate, and benchmark NIST post-quantum cryptographic standards using **OpenSSL >= 3.5** (native FIPS 203 & FIPS 204 support, tested with OpenSSL 4.0.2 on Windows and 3.5.5 on Ubuntu 26.04.1 LTS) and C++17:
- **ML-DSA (FIPS 204):** `ML-DSA-44` (required, Level 2), `ML-DSA-65` (+5 bonus, Level 3), `ML-DSA-87` (Level 5) — hedged and deterministic signing, optional context strings (`0..255` bytes), batch verification.
- **ML-KEM (FIPS 203):** `ML-KEM-512` (required, Level 1), `ML-KEM-768` (Level 3), `ML-KEM-1024` (Level 5) — encapsulation, decapsulation with Fujisaki–Okamoto implicit rejection, batch decapsulation timing.
- **Post-Quantum Certificate Mini-Project:** canonical JSON certificate (`pq::Json` self-written in `include/pq/json.hpp`), domain-separated with `pq-cert-v1`, rejecting unknown fields and ML-KEM CA keys.
- **Bonus A (From-Primitives ML-KEM):** `formula_mlkem.{hpp,cpp}` implements NTT/INTT mod `3329`, `SampleNTT`, `SamplePolyCBD`, `Compress`/`Decompress`, K-PKE, and FO implicit rejection, verified bit-for-bit against OpenSSL.
- **Bonus B (Timing Variance & Rejection Sampling):** `pqbench timing` and `pqbench signdist`.

## Dependencies
- **OpenSSL >= 3.5** (Windows: `D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}` OpenSSL 4.0.2; Ubuntu 26.04.1 LTS: system OpenSSL 3.5.5+ or custom build via `scripts/install_openssl35_linux.sh`)
- **CMake >= 3.20**, C++17 compiler (`MSVC`, `MinGW-w64 GCC`, `Clang`)
- **Catch2 v3.5.3** (`find_package(Catch2 3 QUIET)` or automatic tarball `FetchContent`)
- **No `nlohmann_json` dependency:** self-contained RFC 8259 parser/serializer in `include/pq/json.hpp`.

## Repository Layout
```
lab6/
├── CMakeLists.txt
├── guide.md                           # Step-by-step build, CLI, and bench guide (Windows + Ubuntu)
├── kat/vectors.json                   # FIPS 203 / FIPS 204 KAT vectors
├── include/pq/                        # Public C++17 headers (incl. json.hpp)
├── src/                               # Implementation + pqtool (main.cpp) + pqbench (bench_main.cpp)
├── tests/test_pq.cpp                  # Catch2 unit, negative, cert, CLI & formula tests
└── scripts/
    ├── build_windows.bat              # Windows msvc | gcc | clang build + ctest
    ├── build_linux.sh                 # Ubuntu gcc | clang build + ctest
    ├── bench.bat / bench.sh           # Standardized N>=30 warmup/block benchmark runners
    ├── plot_bench.py                  # 95% Student-t CI summaries & cross-OS plots
    └── install_openssl35_linux.sh     # Optional OpenSSL 3.5 builder for Ubuntu 22.04/24.04
```

## Quick Build & Test

**Windows (MSVC / MinGW-w64 GCC / Clang):**
```bat
scripts\build_windows.bat msvc
scripts\build_windows.bat gcc
scripts\build_windows.bat clang
```

**Ubuntu Linux:**
```bash
bash scripts/build_linux.sh gcc
bash scripts/build_linux.sh clang
```

Out-of-source manual build:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Example CLI Usage (`pqtool`)
```bash
pqtool params
pqtool --kat kat/vectors.json
pqtool formula-demo

pqtool keygen --algo mldsa-44 --pub pub.pem --priv priv.pem
pqtool sign   --algo mldsa-44 --priv priv.pem --text "message" --out sig.bin
pqtool verify --algo mldsa-44 --pub pub.pem --sig sig.bin --text "message"

pqtool keygen --algo mlkem-512 --pub kem.pub --priv kem.key
pqtool encaps --algo mlkem-512 --pub kem.pub --ct ct.bin --ss ss.bin
pqtool decaps --algo mlkem-512 --priv kem.key --ct ct.bin --ss ss2.bin --expect ss.bin

pqtool cert-issue  --ca-priv ca.key --ca-algo mldsa-65 --subject alice --subject-pub pub.pem --out cert.json
pqtool cert-verify --ca-pub ca.pub --ca-algo mldsa-65 --cert cert.json --expect-issuer PQ-CA
```

## Standardized Benchmark Parameters (`ML-KEM` / `ML-DSA`)
- Warm-up: `1.5 s` (`>= 1 s`) per case
- Block size: `1,000` ops (bounded by `max_block_bytes = 64 MiB` for `1 MiB` / `8 MiB` payloads)
- Independent runs: `N >= 30` (`--runs 30`, configurable up to `100`)
- Deterministic payload PRNG: `xorshift64` seed `0x9e3779b97f4a7c15` (never for keys/nonces)

## Known Limitations
- On Windows, directory-inherited ACLs apply to private key files written by `--priv` (POSIX sets `0600` strictly).
- Requires OpenSSL >= 3.5; older distributions (e.g., Ubuntu 22.04/24.04) need `scripts/install_openssl35_linux.sh`.
- Formula-level ML-KEM (`formula_mlkem.{hpp,cpp}`) is strictly educational/un-audited and intended for testing/report analysis alongside OpenSSL's FIPS-validated provider.
