# Hướng Dẫn Chi Tiết Lab 5 — Chữ Ký Số Cổ Điển (`ECDSA` & `RSA-PSS`) trên Windows và Ubuntu

Tài liệu này hướng dẫn từng bước cấu hình môi trường, biên dịch đa trình biên dịch, kiểm thử chức năng/KAT/negative tests, chạy benchmark chuẩn hóa và sinh biểu đồ thống kê cho **Lab 5 (`sigtool` + `sigbench`)** trên **Windows 10/11** và **Ubuntu LTS**.

---

## 1. Cấu Trúc Thư Viện & Yêu Cầu Môi Trường

### A. Trên Windows (`MSVC`, `MinGW GCC`, `Clang`)
- **CMake `>= 3.20`**, trình biên dịch C++17:
  - **MSVC:** Chạy từ **x64 Native Tools Command Prompt for VS**.
  - **MinGW-w64 GCC:** `C:\msys64\mingw64\bin\g++.exe` + `mingw32-make.exe` (MSYS2).
  - **Clang:** `C:\msys64\mingw64\bin\clang++.exe` + `mingw32-make.exe` (MSYS2).
- **Thư viện prebuilt chuẩn của repo (`D:/UIT/NT219/libs/`):**
  - **Crypto++ `>= 8.0`** (`D:/UIT/NT219/libs/cryptopp`): header phẳng `include/*.h`, thư viện tĩnh tại `library/{msvc,gcc,clang}/`.
  - **OpenSSL `>= 3.0`** (repo dùng OpenSSL 4.0.2 tại `D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}`).
  - **nlohmann-json (`>= 3.9`) & Catch2 (`v3.5.3`):** Tự động dùng bản cài sẵn hoặc tải qua `CMake FetchContent` ở lần configure đầu tiên.
- **Python (vẽ biểu đồ & chạy notebook):** `numpy`, `pandas`, `matplotlib`, `scipy`. Cài đặt từ thư mục `lab5/`:
  ```bat
  python -m pip install -r benchmark\requirements.txt
  ```

### B. Trên Ubuntu LTS (`GCC` hoặc `Clang`)
- **Cài đặt công cụ cơ bản (nếu chưa có):**
  ```bash
  sudo apt-get update
  sudo apt-get install -y build-essential cmake git pkg-config python3 python3-pip
  ```
- **Thư viện mật mã:** Hệ thống tự tìm ở `~/Desktop/nt219lib/{cryptopp,openssl}/{gcc,clang}/` hoặc gói hệ thống Ubuntu (`libssl-dev libcrypto++-dev nlohmann-json3-dev catch2`):
  ```bash
  # Nếu chưa có ~/Desktop/nt219lib, có thể cài qua apt bằng cờ --install-deps:
  cd lab5
  bash scripts/build_linux.sh gcc --install-deps
  ```
- **Python (vẽ biểu đồ):**
  ```bash
  python3 -m pip install -r benchmark/requirements.txt
  ```

---

## 2. Biên Dịch & Kiểm Thử (Build & CTest)

> [!IMPORTANT]
> Cả `build_windows.bat` và `build_linux.sh` đều build **Release** và chạy `ctest` (`sig_tests`, `sigtool_kat`, `sigtool_cli_e2e`) — **không** tự động chạy benchmark thời gian dài.

### A. Trên Windows (chỉ thử 3 trình biên dịch)
Mở **x64 Native Tools Command Prompt** (cho MSVC) hoặc terminal có sẵn `PATH` tới MSYS2 `mingw64\bin` (cho GCC/Clang), di chuyển vào `lab5\`:

1. **Với MSVC (x64 static CRT `/MT`):**
   ```bat
   cd D:\UIT\NT219\crypto-labs\lab5
   scripts\build_windows.bat msvc
   ```
   Binary sinh ra tại: `build_windows_msvc\Release\sigtool.exe` và `build_windows_msvc\Release\sigbench.exe`.

2. **Với MinGW-w64 GCC:**
   ```bat
   cd D:\UIT\NT219\crypto-labs\lab5
   scripts\build_windows.bat gcc
   ```
   Binary sinh ra tại: `build_windows_gcc\sigtool.exe` và `build_windows_gcc\sigbench.exe`.

3. **Với Clang (MSYS2):**
   ```bat
   cd D:\UIT\NT219\crypto-labs\lab5
   scripts\build_windows.bat clang
   ```
   Binary sinh ra tại: `build_windows_clang\sigtool.exe` và `build_windows_clang\sigbench.exe`.
   *(Lưu ý ABI: Giống Lab 1 khi liên kết Crypto++ prebuilt trên Windows, `Windows Clang` biên dịch & link sạch sẽ `sig_core`, `sigtool.exe`, `sigbench.exe` với `-Werror`, nhưng bỏ qua chạy `ctest`/KAT runtime do xung đột ABI của `library/clang/libcryptopp.a`; hãy dùng bản **MSVC** hoặc **MinGW GCC** để chạy test và benchmark.)*

### B. Trên Ubuntu LTS
Từ thư mục `lab5/`:

1. **Với GCC (`build_ubuntu_gcc/`):**
   ```bash
   cd ~/.../crypto-labs/lab5
   bash scripts/build_linux.sh gcc
   ```
2. **Với Clang (`build_ubuntu_clang/`):**
   ```bash
   cd ~/.../crypto-labs/lab5
   bash scripts/build_linux.sh clang
   ```
   Binary sinh ra tại: `build_ubuntu_gcc/{sigtool,sigbench}` hoặc `build_ubuntu_clang/{sigtool,sigbench}`.

---

## 3. Kiểm Chứng Chức Năng, KAT, Batch-Verify & Bonus Formula

Trước khi benchmark, bạn nên kiểm tra nhanh các chức năng CLI thực tế của `sigtool`:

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

## 4. Chuẩn Bị Môi Trường Trước Khi Chạy Benchmark

Để kết quả đối chiếu Windows vs. Ubuntu công bằng và đúng quy chuẩn báo cáo:
1. Cắm nguồn AC, đóng các ứng dụng nặng (trình duyệt nhiều tab, IDE build, video...).
2. **Trên Windows:** Chuyển Power Plan sang **High performance**:
   ```bat
   powercfg /setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c
   powercfg /getactivescheme
   ```
3. **Trên Ubuntu:** Chuyển CPU governor sang **performance**:
   ```bash
   sudo cpupower frequency-set -g performance
   cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
   ```

### Giao thức Benchmark Chuẩn Hóa (`sigbench`)
- **Warm-up:** `1.5 s` cho mỗi case hash / sign / verify (`<= 1.0 s`, tối thiểu 1 vòng cho RSA-3072 keygen).
- **Kích thước thông điệp:** `1 KiB`, `16 KiB`, `1 MiB`, `8 MiB` (`1024, 16384, 1048576, 8388608`).
- **Số thao tác mỗi block:** `1,000 ops/block` cho `1 KiB` và `16 KiB`; tự giới hạn bởi `max_block_bytes = 64 MiB` cho payload lớn (`64 ops` ở `1 MiB`, `8 ops` ở `8 MiB`); `1 op/sample` cho RSA-3072 keygen.
- **Số lượt đo độc lập:** Mặc định `N = 30` (có thể tăng `RUNS=50` hoặc `RUNS=100`, giữ trong khoảng `30 <= N <= 100`).
- **Dữ liệu tổng hợp đồng nhất:** Thuật toán `xorshift64` với seed cố định `0x9e3779b97f4a7c15` trên cả 2 OS (**tuyệt đối không** dùng cho khóa, nonce ECDSA hay salt RSA-PSS).

---

## 5. Chạy Benchmark Trên Từng Hệ Điều Hành

### Bước 5.1 — Chạy trên Windows
Từ thư mục `lab5\`:
```bat
REM Chạy với binary MSVC (mặc định; hỗ trợ thêm gcc hoặc clang)
scripts\bench.bat msvc
```
Tuỳ chọn nâng `N=50` hoặc `N=100` (nếu muốn CI hẹp hơn, mặc định `N=30`):
```bat
set RUNS=50
set KEYGEN_RUNS=30
scripts\bench.bat msvc
```
Dữ liệu JSON thô và thông tin phần cứng sẽ được ghi vào:
- `Output\windows\logs\hardware.json`
- `Output\windows\kat\kat_results.txt`
- `Output\windows\benchmarks\windows_{ecdsa-p256,ecdsa-p384,rsa-pss-3072}.json`
- `Output\windows\benchmarks\windows_timing_{ecdsa-p256,rsa-pss-3072}.json`

### Bước 5.2 — Chạy trên Ubuntu
Từ thư mục `lab5/`:
```bash
bash scripts/bench.sh gcc
```
Dữ liệu thô được ghi tương ứng vào `Output/ubuntu/`:
- `Output/ubuntu/logs/hardware.json`
- `Output/ubuntu/kat/kat_results.txt`
- `Output/ubuntu/benchmarks/ubuntu_{ecdsa-p256,ecdsa-p384,rsa-pss-3072}.json`
- `Output/ubuntu/benchmarks/ubuntu_timing_{ecdsa-p256,rsa-pss-3072}.json`

*(Tùy chọn nâng cao: trên Ubuntu có thể mở `benchmark/lab5_benchmark.ipynb` với `RUN_ACCEL = True` ở mục 6 để đo tác động tắt cờ phần cứng OpenSSL `OPENSSL_ia32cap`.)*

---

## 6. Sinh Bảng Thống Kê & Biểu Đồ 95% Student-t CI

Sau khi chạy benchmark trên 1 OS (hoặc sau khi đã có đủ dữ liệu **cả Windows và Ubuntu** trong `Output/`), chạy kịch bản tổng hợp:

### Trên Windows
```bat
cd D:\UIT\NT219\crypto-labs\lab5
python scripts\plot_bench.py
```

### Trên Ubuntu
```bash
cd ~/.../crypto-labs/lab5
python3 scripts/plot_bench.py
```

Kết quả được xuất tự động:
- **Cho từng OS (`Output/<os>/`):**
  - Bảng CSV (`tables/summary.csv`, `tables/sizes.csv`, `tables/timing_variance.csv`) gồm Mean, Median, SD, 95% Student-t CI (`ci95_lo_us`, `ci95_hi_us`), throughput (`ops/s`, `MiB/s`).
  - Biểu đồ PNG có thanh sai số **95% Student-t CI** (`plots/`):
    - `latency_vs_size.png`
    - `throughput_ops_sec.png`
    - `keygen_latency.png`
    - `hash_dominance.png`
    - `timing_variance.png`
- **Đối chiếu chéo Windows vs. Ubuntu (`Output/compare/` — tự sinh khi có đủ cả 2 OS):**
  - `cross_os_summary.csv`
  - `cross_os_latency_ratio.png` (tỷ số độ trễ `Windows / Ubuntu` kèm 95% CI lan truyền sai số bậc nhất).

---

## 7. Checklist Hồ Sơ Trước Khi Tổng Hợp Báo Cáo

1. [ ] `Output/windows/logs/hardware.json` & `Output/ubuntu/logs/hardware.json` ghi đủ CPU, RAM, Storage, Power Plan/Governor, Compiler/Flags, OpenSSL & Crypto++ version.
2. [ ] `Output/{windows,ubuntu}/kat/kat_results.txt` đạt `53/53 passed, 0 failed`.
3. [ ] Đủ 5 file JSON mỗi OS trong `Output/{windows,ubuntu}/benchmarks/` với `runs >= 30`.
4. [ ] Đã chạy lại `python scripts/plot_bench.py` **sau khi hoàn tất cả 2 OS** để làm mới toàn bộ `Output/{windows,ubuntu}/{tables,plots}` và `Output/compare/`.
5. [ ] Copy biểu đồ cần chèn báo cáo sang `docs/image/lab5/` và cập nhật số liệu vào `lab5/docs/report.md` lẫn `docs/report.tex`.
