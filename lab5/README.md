# Lab 5 — Classical Digital Signatures (ECDSA, RSA-PSS)

`sigtool` is a C++17 command-line tool for generating keys and producing/verifying **detached signatures** with ECDSA (`ecdsa-p256`, `ecdsa-p384`; deterministic RFC 6979 nonces) and RSA-PSS-3072 (`rsa-pss-3072`, SHA-256/SHA-384, MGF1, `salt = hashLen`, `e = 65537`). `sigbench` is its standardized benchmark engine; `scripts/plot_bench.py` and `benchmark/lab5_benchmark.ipynb` compute statistics (Mean, Median, SD, 95% Student-t CI) and plots under `Output/`.

> Educational code. Keys committed to the repo or KAT files are test keys only. Master report: [../docs/report.tex](../docs/report.tex) ([../docs/NT219_Report.pdf](../docs/NT219_Report.pdf)) · Root map: [../README.md](../README.md).

---

## Features

- ECDSA P-256 (required) and P-384 (+5 bonus), deterministic nonces (Crypto++ `ECDSA_RFC6979`)
- RSA-PSS: 3072-bit modulus, `e = 65537`, SHA-256 (optional SHA-384), MGF1, `salt = hashLen` random salt per signature (OpenSSL EVP)
- Keys: PKCS#8 / SPKI in PEM or DER with strict validation; signatures: raw / DER / hex / base64
- Fail-closed errors with stable exit codes (`0..9`), `batch-verify` (multi-threaded), `--kat` runner (`53` vectors), `--key` alias compatibility alongside `--priv`/`--pub`
- Catch2 unit tests + KAT + end-to-end CLI tests (`ctest`), standardized `scripts/bench.{bat,sh}`, `scripts/plot_bench.py`, bonus `formula-demo`, and `sigbench timing`

---

## Dependencies & Library Layout

| Component | Version | Notes |
|---|---|---|
| CMake | ≥ 3.20 | Out-of-source build (`build_<os>_<compiler>/`) |
| C++ compiler | C++17 | MSVC `/W4 /MT`, MinGW-w64 GCC, MSYS2 Clang, Ubuntu GCC & Clang |
| OpenSSL | ≥ 3.0 (3.5.5 / 4.0.2) | Keys, PEM/DER, RSA-PSS (`D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}` on Win; `~/Desktop/nt219lib/openssl/{gcc,clang}` or `libssl-dev` on Ubuntu) |
| Crypto++ | ≥ 8.0 (8.9.0) | ECDSA + RFC 6979 (`D:/UIT/NT219/libs/cryptopp` on Win; `~/Desktop/nt219lib/cryptopp/{gcc,clang}` or `libcrypto++-dev` on Ubuntu) |
| nlohmann-json | ≥ 3.9 | Auto-fetched (`v3.11.3`) if missing |
| Catch2 | v3 | Auto-fetched (`v3.5.3`) if missing |
| Python (plots/notebook) | ≥ 3.9 | `pip install -r benchmark/requirements.txt` (`numpy`, `pandas`, `matplotlib`, `scipy`) |

Ubuntu fresh setup:
```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake git pkg-config python3 python3-pip
# Install crypto deps via apt automatically if ~/Desktop/nt219lib is absent:
bash scripts/build_linux.sh gcc --install-deps
python3 -m pip install -r benchmark/requirements.txt
```

---

## Biên Dịch & Kiểm Thử (Build & CTest)

> Cả `scripts/build_windows.bat` và `scripts/build_linux.sh` đều build **Release** và chạy `ctest` (`sig_tests`, `sigtool_kat`, `sigtool_cli_e2e`) — **không** tự động chạy benchmark thời gian dài.

### Trên Windows (MSVC, MinGW-w64 GCC, Clang)
Mở **x64 Native Tools Command Prompt** (cho MSVC) hoặc terminal có `C:\msys64\mingw64\bin` trong `PATH` (cho GCC/Clang), di chuyển vào `lab5\`:

```bat
cd D:\UIT\NT219\crypto-labs\lab5

REM 1. MSVC (static CRT /MT) -> build_windows_msvc\Release\{sigtool,sigbench}.exe
scripts\build_windows.bat msvc

REM 2. MinGW-w64 GCC -> build_windows_gcc\{sigtool,sigbench}.exe
scripts\build_windows.bat gcc

REM 3. MSYS2 Clang -> build_windows_clang\{sigtool,sigbench}.exe
scripts\build_windows.bat clang
```
*(Lưu ý ABI: Giống Lab 1 khi liên kết Crypto++ prebuilt trên Windows, `Windows Clang` biên dịch & link sạch `sig_core`, `sigtool.exe`, `sigbench.exe` với `-Werror`, nhưng bỏ qua chạy `ctest`/KAT runtime do xung đột ABI của `library/clang/libcryptopp.a`; hãy dùng **MSVC** hoặc **MinGW GCC** để chạy test và benchmark.)*

### Trên Ubuntu LTS (`GCC` hoặc `Clang`)
```bash
cd /path/to/crypto-labs/lab5
bash scripts/build_linux.sh gcc     # -> build_ubuntu_gcc/{sigtool,sigbench}
bash scripts/build_linux.sh clang   # -> build_ubuntu_clang/{sigtool,sigbench}
```

---

## Kiểm Chứng Chức Năng CLI, KAT & Bonus Formula

### Trên Windows (ví dụ MSVC)
```bat
set TOOL=build_windows_msvc\Release\sigtool.exe
mkdir work_demo

%TOOL% --help
%TOOL% --kat kat\vectors.json
%TOOL% formula-demo

REM 1. Sinh cặp khóa ECDSA-P256, ECDSA-P384 (+5 bonus) và RSA-PSS-3072
%TOOL% keygen --algo ecdsa-p256 --pub work_demo\ec256.pub.pem --priv work_demo\ec256.priv.pem
%TOOL% keygen --algo ecdsa-p384 --pub work_demo\ec384.pub.pem --priv work_demo\ec384.priv.pem
%TOOL% keygen --algo rsa-pss-3072 --pub work_demo\rsa.pub.pem --priv work_demo\rsa.priv.pem

REM 2. Ký & xác thực chữ ký rời (UTF-8, raw/der/hex/base64, hoặc alias --key)
%TOOL% sign --algo ecdsa-p256 --priv work_demo\ec256.priv.pem --text "NT219 Lab 5 UTF-8" --out work_demo\msg.sig
%TOOL% verify --algo ecdsa-p256 --pub work_demo\ec256.pub.pem --sig work_demo\msg.sig --text "NT219 Lab 5 UTF-8"

REM 3. Negative checks (kỳ vọng FAIL / non-zero exit code)
%TOOL% verify --algo ecdsa-p256 --pub work_demo\ec256.pub.pem --sig work_demo\msg.sig --text "NT219 Tampered"
%TOOL% sign --algo ecdsa-p256 --priv work_demo\ec256.priv.pem --hash sha384 --text "policy test"
```

### Trên Ubuntu (`build_ubuntu_gcc/`)
```bash
TOOL=./build_ubuntu_gcc/sigtool
mkdir -p work_demo

"$TOOL" --help
"$TOOL" --kat kat/vectors.json
"$TOOL" formula-demo

"$TOOL" keygen --algo ecdsa-p256 --pub work_demo/ec256.pub.pem --priv work_demo/ec256.priv.pem
"$TOOL" sign   --algo ecdsa-p256 --priv work_demo/ec256.priv.pem --text "NT219 Lab 5 UTF-8" --out work_demo/msg.sig
"$TOOL" verify --algo ecdsa-p256 --pub work_demo/ec256.pub.pem --sig work_demo/msg.sig --text "NT219 Lab 5 UTF-8"

# Negative check: thông điệp bị sửa -> exit code = 1
"$TOOL" verify --algo ecdsa-p256 --pub work_demo/ec256.pub.pem --sig work_demo/msg.sig --text "NT219 Tampered" || echo "Rejected as expected"
```

---

## Benchmark Chuẩn Hóa (`sigbench`) & Sinh Biểu Đồ 95% CI

### Chuẩn bị môi trường
1. Cắm nguồn AC, đóng các ứng dụng nền nặng.
2. **Windows:** Chuyển Power Plan sang **High performance**:
   ```bat
   powercfg /setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c
   powercfg /getactivescheme
   ```
3. **Ubuntu:** Chuyển CPU governor sang **performance**:
   ```bash
   sudo cpupower frequency-set -g performance
   cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
   ```

### Giao thức đo `sigbench-v2`
- **Warm-up:** `1.5 s` cho mỗi case hash / sign / verify (`<= 1.0 s`, tối thiểu 1 vòng cho RSA-3072 keygen).
- **Kích thước thông điệp:** `1 KiB`, `16 KiB`, `1 MiB`, `8 MiB` (`1024, 16384, 1048576, 8388608`).
- **Số thao tác mỗi block:** `1,000 ops/block` cho `1 KiB` và `16 KiB`; tự giới hạn bởi `max_block_bytes = 64 MiB` cho payload lớn (`64 ops` ở `1 MiB`, `8 ops` ở `8 MiB`); `1 op/sample` cho RSA-3072 keygen.
- **Số lượt đo độc lập:** Mặc định `N = 30` (có thể đặt `RUNS=50` hoặc `RUNS=100`, giữ trong khoảng `30 <= N <= 100`).
- **Dữ liệu tổng hợp đồng nhất:** `xorshift64` seed `0x9e3779b97f4a7c15` trên cả 2 OS (không dùng cho khóa, nonce ECDSA hay salt RSA-PSS).

### Chạy Benchmark & Vẽ Biểu Đồ
**Windows (từ `lab5\`):**
```bat
scripts\bench.bat msvc
REM Tuỳ chọn tăng số lượt: set RUNS=50 & set KEYGEN_RUNS=30 & scripts\bench.bat msvc
python scripts\plot_bench.py
```

**Ubuntu (từ `lab5/`):**
```bash
bash scripts/bench.sh gcc
python3 scripts/plot_bench.py
```
*(Tùy chọn trên Ubuntu: mở `benchmark/lab5_benchmark.ipynb` với `RUN_ACCEL = True` ở mục 6 để đo tác động tắt cờ phần cứng OpenSSL `OPENSSL_ia32cap`.)*

Kết quả sinh tự động:
- Thô per-OS (`Output/<os>/`): `logs/hardware.json`, `kat/kat_results.txt` (`53/53 passed, 0 failed`), `benchmarks/<os>_{ecdsa-p256,ecdsa-p384,rsa-pss-3072}.json`, `benchmarks/<os>_timing_{ecdsa-p256,rsa-pss-3072}.json`.
- Bảng tổng hợp & Đồ thị 95% Student-t CI (`Output/<os>/tables/`, `Output/<os>/plots/`): `latency_vs_size.png`, `throughput_ops_sec.png`, `keygen_latency.png`, `hash_dominance.png`, `timing_variance.png`.
- Đối chiếu chéo Windows vs. Ubuntu (`Output/compare/` — tự sinh khi đủ dữ liệu cả 2 OS): `cross_os_summary.csv` và `cross_os_latency_ratio.png`.

---

## Known Limitations

- Private keys are stored unencrypted (encrypted PEM is rejected, never prompts); file mode `0600` is enforced on POSIX only.
- ECDSA signatures are not low-s normalized (malleable `(r, n−s)`); DER parsing is strict, raw parsing fixed-width.
- P-256 accepts only SHA-256; public points must be uncompressed internally.
- `formula-demo` code is variable-time and educational only; RSA exponentiation takes several seconds.
- Windows Clang skips runtime CTest/KAT execution due to the prebuilt Crypto++ ABI mismatch; use `msvc` or `gcc` for runtime verification and benchmarks.
