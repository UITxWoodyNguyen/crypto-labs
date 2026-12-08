# Lab 4 — Hướng Dẫn Toàn Diện: Build, Kiểm Thử, Tấn Công Giáo Dục & Benchmark (Windows + Ubuntu)

Tài liệu này hướng dẫn đầy đủ cách biên dịch, kiểm chứng KAT/Unit Tests/Negative Tests, cấu hình X.509/Apache TLS 1.3, chạy hai thực nghiệm tấn công (Length Extension & MD5 Collision), chạy benchmark đa nền tảng và vẽ biểu đồ thống kê cho **Lab 4** trên cả **Windows 10/11** và **Ubuntu LTS**.

---

## 0. Tổng quan Giao thức & Các Cải Tiến Đã Áp Dụng

### 0.1. Kiến trúc công cụ
- `hashtool`: Bộ công cụ C++17 (trên nền OpenSSL 3.x + Crypto++) gồm 5 lệnh chính:
  - `hash`: Băm SHA-2 (`sha224`, `sha256`, `sha384`, `sha512`), SHA-3 (`sha3-224`, `sha3-256`, `sha3-384`, `sha3-512`), SHAKE XOF (`shake128`, `shake256` kèm `--outlen`), hỗ trợ I/O hằng bộ nhớ `stream` (1 MiB buffer) và `mmap` (cửa sổ trượt 256 MiB).
  - `cert-verify`: Phân tích DER/PEM X.509 v3, kiểm tra canonical DER, tính nhất quán thuật toán ký và xác thực chữ ký fail-closed.
  - `gen-data`: Sinh dữ liệu tổng hợp định danh theo seed cố định (`xorshift64` little-endian) **chỉ dùng cho benchmark lặp lại giữa Windows và Linux** (tuyệt đối không dùng làm khóa/IV/nonce).
  - `bench`: Đo hiệu năng theo block đa-ops với warm-up, thống kê Student-t 95% CI và xuất CSV 14 cột.
  - `--kat`: Kiểm chuẩn NIST KAT (`tests/vectors/nist_hash_vectors.json`, 82 vectors).
- `length_extension_demo`: Demo ngoại tuyến tấn công Length Extension trên cấu trúc `SHA-256(k || m)` và đối chiếu phòng vệ bằng HMAC / SHA3-256.
- `attacks/md5_collision/make_md5_collision_demo.py`: Tạo 2 file C++ khác hành vi nhưng trùng MD5 bằng `md5_fastcoll` / `fastcoll`.

### 0.2. Giao thức Benchmark chuẩn hóa (đã sửa lỗi protocol & dữ liệu khác OS)
1. **Định nghĩa `operation` và `ops_per_block` thích nghi:**
   - 1 **operation** = 1 lần băm trọn vẹn toàn bộ tệp (`open -> stream/mmap -> hash -> finalize`).
   - Do lặp lại 1.000 lần với tệp `100 MB` hoặc `1 GB` tạo khối lượng đo phi thực tế (100 GiB–1 TiB mỗi mẫu), `hashtool bench` tự động chọn số ops mỗi block theo mục tiêu $\approx 128\text{ MiB/block}$, kẹp trong `[1, 1000]`:
     $$\text{ops\_per\_block} = \text{clamp}\!\left(\left\lfloor \frac{128\text{ MiB}}{\text{size\_bytes}} \right\rfloor,\ 1,\ 1000\right)$$
     - Tệp $\le 128\text{ KiB}$ $\rightarrow$ `1000 ops/block`
     - `1MB` ($1{,}048{,}576\text{ B}$) $\rightarrow$ **`128 ops/block`** (`128 MiB/block`, triệt tiêu sai số lượng tử hóa `GetProcessTimes` 15.625 ms trên Windows)
     - `100MB` ($104{,}857{,}600\text{ B}$) $\rightarrow$ **`1 op/block`**
     - `1GB` ($1{,}073{,}741{,}824\text{ B}$) $\rightarrow$ **`1 op/block`**
   - Có thể ghi đè thủ công bằng `--ops-per-block N` (hoặc biến môi trường `OPS_PER_BLOCK`).
2. **Dữ liệu tổng hợp đồng nhất giữa Windows và Linux:**
   - Cả hai script `run_tests_and_bench.bat` và `run_tests_and_bench.sh` đều dùng:
     `hashtool gen-data --size <bytes> --seed 0x9e3779b97f4a7c15 --out <file>`
   - Giá trị kiểm chứng chuẩn cho `1MB.bin` (seed `0x9e3779b97f4a7c15`):
     `SHA-256 = f29fb072131fcfc725b5ec446ad19960b2b1b4fd78a3cbf5867009111fe602e0`
3. **Định dạng CSV 14 cột của `hashtool bench`:**
   ```text
   os,algorithm,io_mode,size_label,size_bytes,ops_per_block,block_bytes,run_id,block_elapsed_ms,elapsed_ms,throughput_mbps,cpu_ms,warmup_sec,data_seed
   ```
   - `block_elapsed_ms`: tổng thời gian thực của cả block (`ops_per_block` lần băm).
   - `elapsed_ms`: độ trễ trung bình mỗi phép băm trong block (`block_elapsed_ms / ops_per_block`).
   - `throughput_mbps`: thông lượng MiB/s (`block_bytes / 1048576 / block_elapsed_s`).
   - `cpu_ms`: thời gian CPU trung bình mỗi phép băm (`block_cpu_ms / ops_per_block`).
4. **Thống kê & Biểu đồ (Error Bars = 95% Student-t CI):**
   - `scripts/plot_bench.py` và `notebooks/lab4_benchmark_analysis.ipynb` tính chính xác `mean`, `median`, `std`, `ci95_low`, `ci95_high`, `ci95_halfwidth` theo phân phối **Student-t** ($N \ge 30$, $t_{0.975, 29} \approx 2.0452$) và vẽ 3 biểu đồ 300 DPI kèm error bars 95% CI.

---

## 1. Hướng Dẫn Trên Windows 10/11 (MSVC & MinGW-w64)

Mọi lệnh mặc định chạy từ thư mục `lab4\` (ví dụ: `D:\UIT\NT219\crypto-labs\lab4`).

### 1.1. Công cụ và thư viện yêu cầu
- **CMake >= 3.20** và **Git** (để FetchContent tải Catch2 v3.5.3 nếu chưa cài sẵn).
- **Trình biên dịch (chọn 1):**
  - **MSVC** (Visual Studio 2022/2026 — Desktop development with C++).
  - **MinGW-w64 GCC** (MSYS2 UCRT64/MinGW64, có `g++`, `mingw32-make`).
- **Thư viện cấu hình sẵn trong `CMakeLists.txt`:**
  - Crypto++: `D:/UIT/NT219/libs/cryptopp` (tìm qua `../cmake/FindCryptoPP.cmake`).
  - OpenSSL 3.x: `D:/UIT/NT219/libs/openssl/msvc` (cho MSVC), `.../gcc` (cho MinGW), `.../clang` (cho Clang).
- **Python 3** (để vẽ biểu đồ): `pip install numpy pandas matplotlib scipy` (hoạt động cả khi thiếu `scipy` vì `plot_bench.py` có bảng tra Student-t dự phòng).

### 1.2. Biên dịch (Build) & Chạy CTest

#### Cách A: MSVC (khuyên dùng cho `run_tests_and_bench.bat`)
Mở **x64 Native Tools Command Prompt** hoặc PowerShell đã có `cmake`:
```powershell
cd D:\UIT\NT219\crypto-labs\lab4
cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_msvc --config Release
ctest --test-dir build_windows_msvc -C Release --output-on-failure
```
Chạy trực tiếp Catch2 để xem chi tiết số lượng test case & assertions (kỳ vọng: `46 test cases`, `2527 assertions`):
```powershell
.\build_windows_msvc\Release\lab4_tests.exe
```

#### Cách B: MinGW-w64 GCC
```powershell
cd D:\UIT\NT219\crypto-labs\lab4
cmake -S . -B build_windows_gcc -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_gcc -j
ctest --test-dir build_windows_gcc --output-on-failure
```
*(Nếu dùng OpenSSL dạng DLL, đảm bảo `libcrypto-3-x64.dll` và `libssl-3-x64.dll` nằm trong `PATH` hoặc cùng thư mục file `.exe`.)*

### 1.3. Chạy bộ kiểm thử & Benchmark tự động (`scripts\run_tests_and_bench.bat`)

#### Bước 1: Ghim Power Plan về High Performance (bắt buộc cho số liệu báo cáo)
Mở PowerShell/CMD:
```powershell
powercfg /setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c
powercfg /getactivescheme
```
*(Đóng bớt ứng dụng nặng, cắm nguồn sạc, và tạm thời hạn chế tác vụ quét nền nếu đo full 1 GiB.)*

#### Bước 2: Chạy đầy đủ kiểm thử + benchmark ($N = 30$, warm-up $2\text{ s}$, gồm `1MB`, `100MB`, `1GB`)
```bat
cd D:\UIT\NT219\crypto-labs\lab4
scripts\run_tests_and_bench.bat
```
> **Lưu ý thời gian:** Chạy đủ 30 vòng cho `1MB` (`128 ops/block`), `100MB` (`1 op/block`), và `1GB` (`1 op/block`) qua 4 thuật toán $\times$ 2 chế độ I/O (tổng 720 hàng CSV) thường mất khoảng **20–30 phút**.

#### Các biến môi trường tùy chọn cho `run_tests_and_bench.bat`
- **Test nhanh không đo 1 GiB (chỉ kiểm tra quy trình, không dùng cho báo cáo):**
  ```bat
  set QUICK=1
  set RUNS=5
  set OS_DIR=Output\windows_smoke
  scripts\run_tests_and_bench.bat
  ```
- **Giữ nguyên thư mục `Output\windows` hiện có (ghi sang thư mục khác):**
  ```bat
  set OS_DIR=Output\windows_new
  scripts\run_tests_and_bench.bat
  ```
- **Chạy với MinGW GCC thay vì MSVC:**
  ```bat
  set BIN_DIR=build_windows_gcc
  scripts\run_tests_and_bench.bat
  ```
- **Đổi seed hoặc ép cố định `ops_per_block`:**
  ```bat
  set DATA_SEED=0x9e3779b97f4a7c15
  set OPS_PER_BLOCK=128
  ```

### 1.4. Chạy thủ công từng lệnh CLI trên Windows

```powershell
cd D:\UIT\NT219\crypto-labs\lab4
$BIN = ".\build_windows_msvc\Release\hashtool.exe"

# 1) Băm chuỗi UTF-8 & XOF SHAKE
& $BIN hash --algo sha256 --text "NT219 Lab 4"
& $BIN hash --algo shake256 --text "NT219" --outlen 64

# 2) Sinh dữ liệu benchmark seed cố định & kiểm tra mã SHA-256
& $BIN gen-data --size 1048576 --seed 0x9e3779b97f4a7c15 --out 1MB.bin
& $BIN hash --algo sha256 --in 1MB.bin
# Kỳ vọng: f29fb072131fcfc725b5ec446ad19960b2b1b4fd78a3cbf5867009111fe602e0  1MB.bin

# 3) Chạy benchmark thủ công 1 cấu hình (tự chọn ops_per_block=128 cho 1MB)
& $BIN bench --algo sha256 --in 1MB.bin --io mmap --runs 30 --warmup-sec 2 `
  --data-seed 0x9e3779b97f4a7c15 --size-label 1MB --os-label windows --csv bench_test.csv

# 4) Kiểm chuẩn NIST KAT (82/82)
& $BIN --kat tests\vectors\nist_hash_vectors.json

# 5) Phân tích & xác thực X.509
& $BIN cert-verify --cert pki_tls\out\server.crt --issuer pki_tls\out\ca.crt

# 6) Demo tấn công Length Extension (offline sandbox)
.\build_windows_msvc\Release\length_extension_demo.exe selftest --out-dir Output\windows\attacks\length_extension
```

### 1.5. Triển khai Apache HTTPS (TLS 1.3) & Kiểm chứng trên Windows
*(Yêu cầu giải nén Apache Lounge 2.4 vào `C:\Apache24` và mở Command Prompt **Run as Administrator**)*:
```bat
cd D:\UIT\NT219\crypto-labs\lab4
pki_tls\install_apache_tls.bat C:\Apache24
"C:\Apache24\bin\httpd.exe" -k install
"C:\Apache24\bin\httpd.exe" -k start
pki_tls\tls_check.bat C:\Apache24 localhost 443
```
*(Log xác thực sẽ được lưu tại `Output\windows\test_results\tls_verification.log`.)*

### 1.6. Tạo bảng thống kê & Biểu đồ (Error Bars = 95% Student-t CI) trên Windows
```powershell
cd D:\UIT\NT219\crypto-labs\lab4
python scripts\plot_bench.py --out-dir Output\windows\benchmarks --sync-docs-images ..\docs\image\lab4
```
Kết quả sinh ra trong `Output\windows\benchmarks\`:
- Bảng CSV: `statistical_summary.csv`, `latency_ms.csv`, `sha2_vs_sha3_ratios.csv`, `stream_vs_mmap.csv`, `cpu_utilization.csv`.
- 3 biểu đồ 300 DPI (đã đồng bộ sang `docs\image\lab4\`):
  - `throughput_comparison.png`
  - `latency_comparison.png`
  - `os_stability_boxplot_100MB.png`

---

## 2. Hướng Dẫn Trên Ubuntu LTS (GCC & Clang)

Mọi lệnh chạy từ thư mục `lab4/` (ví dụ: `~/crypto-labs/lab4`). Lưu ý giữ nguyên chữ hoa của thư mục `Output/ubuntu` trên hệ thống tệp phân biệt hoa-thường của Linux.

### 2.1. Cài đặt công cụ & thư viện
```bash
sudo apt update
sudo apt install -y build-essential cmake g++ clang git libssl-dev \
    libcrypto++-dev apache2 openssl linux-tools-common \
    python3 python3-numpy python3-pandas python3-matplotlib python3-scipy
```
> **Lưu ý đường dẫn thư viện theo `CMakeLists.txt`:**
> - Crypto++ được tìm tại `~/Desktop/nt219lib/cryptopp/{include,gcc/lib}` hoặc gói hệ thống `/usr/include/crypto++`.
> - OpenSSL được tìm tại `~/Desktop/nt219lib/openssl/gcc` (hoặc `clang`). Nếu bạn dùng OpenSSL hệ thống (`/usr`), truyền thêm `-DOPENSSL_ROOT_DIR=/usr` khi cấu hình CMake.

### 2.2. Biên dịch (Build) & Chạy CTest

#### Cách A: GCC (mặc định cho `run_tests_and_bench.sh`)
```bash
cd ~/crypto-labs/lab4
cmake -S . -B build_ubuntu_gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_gcc --parallel
ctest --test-dir build_ubuntu_gcc --output-on-failure
./build_ubuntu_gcc/lab4_tests
```

#### Cách B: Clang
```bash
cd ~/crypto-labs/lab4
cmake -S . -B build_ubuntu_clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_clang --parallel
ctest --test-dir build_ubuntu_clang --output-on-failure
```

### 2.3. Chạy bộ kiểm thử & Benchmark tự động (`scripts/run_tests_and_bench.sh`)

#### Bước 1: Ghim CPU Governor sang `performance`
```bash
sudo cpupower frequency-set -g performance
# Hoặc:
echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor
cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
```

#### Bước 2: Đảm bảo quyền thực thi & chạy full suite ($N = 30$, warm-up $2\text{ s}$)
```bash
cd ~/crypto-labs/lab4
chmod +x scripts/run_tests_and_bench.sh pki_tls/*.sh
./scripts/run_tests_and_bench.sh
```

#### Các biến môi trường tùy chọn cho `run_tests_and_bench.sh`
- **Smoke test nhanh (bỏ qua 1 GiB):**
  ```bash
  QUICK=1 RUNS=5 OS_DIR=Output/ubuntu_smoke ./scripts/run_tests_and_bench.sh
  ```
- **Chạy kèm demo MD5 Collision (`hashclash`):**
  ```bash
  MD5_FASTCOLL=/path/to/md5_fastcoll ./scripts/run_tests_and_bench.sh
  ```
- **Chạy với bản build Clang:**
  ```bash
  BUILD_DIR=build_ubuntu_clang OS_DIR=Output/ubuntu_clang ./scripts/run_tests_and_bench.sh
  ```

### 2.4. Kiểm chứng dữ liệu tổng hợp & Chạy thủ công từng lệnh CLI trên Ubuntu

```bash
cd ~/crypto-labs/lab4
BIN=./build_ubuntu_gcc/hashtool

# 1) Sinh tệp 1MB với cùng seed của Windows và đối chiếu SHA-256
$BIN gen-data --size 1048576 --seed 0x9e3779b97f4a7c15 --out /tmp/1MB.bin
$BIN hash --algo sha256 --in /tmp/1MB.bin
# PHẢI khớp tuyệt đối với Windows:
# f29fb072131fcfc725b5ec446ad19960b2b1b4fd78a3cbf5867009111fe602e0  /tmp/1MB.bin

# 2) Chạy benchmark thủ công
$BIN bench --algo sha256 --in /tmp/1MB.bin --io mmap --runs 30 --warmup-sec 2 \
  --data-seed 0x9e3779b97f4a7c15 --size-label 1MB --os-label ubuntu --csv /tmp/bench.csv

# 3) Chạy NIST KAT (82/82) & Length Extension demo
$BIN --kat tests/vectors/nist_hash_vectors.json
./build_ubuntu_gcc/length_extension_demo selftest --out-dir Output/ubuntu/attacks/length_extension
```

### 2.5. Triển khai Apache HTTPS (Private Instance cổng 8443) trên Ubuntu
Script `pki_tls/apache_linux_demo.sh` chạy một tiến trình Apache riêng ở cổng `8443`, **không chạm tới cấu hình `apache2` hệ thống**:
```bash
cd ~/crypto-labs/lab4
bash pki_tls/gen_local_pki.sh
bash pki_tls/apache_linux_demo.sh start
bash pki_tls/tls_check.sh localhost 8443 pki_tls/out/ca.crt Output/ubuntu/test_results/tls_verification.log
# Khi xong:
bash pki_tls/apache_linux_demo.sh stop
```

### 2.6. Demo MD5 Collision (`hashclash` / `md5_fastcoll`) trên Ubuntu
```bash
# 1) Biên dịch md5_fastcoll (nếu chưa có)
git clone https://github.com/cr-marcstevens/hashclash ~/hashclash
cd ~/hashclash && ./build.sh

# 2) Chạy kịch bản tạo 2 file C++ va chạm MD5 (collision_A.cpp & collision_B.cpp)
cd ~/crypto-labs/lab4
python3 attacks/md5_collision/make_md5_collision_demo.py \
  --fastcoll ~/hashclash/bin/md5_fastcoll \
  --out-dir Output/ubuntu/attacks/md5_collision \
  --hashtool ./build_ubuntu_gcc/hashtool
```

### 2.7. Vẽ biểu đồ & Xuất bảng thống kê trên Ubuntu
```bash
cd ~/crypto-labs/lab4
python3 scripts/plot_bench.py --out-dir Output/ubuntu/benchmarks --sync-docs-images ../docs/image/lab4
```

---

## 3. Quy Trình Đồng Bộ Số Liệu Chéo Hai OS & Xử Lý Sự Cố

### 3.1. Quy trình chuẩn sau khi chạy Benchmark trên cả 2 OS
1. Trên **Windows**: chạy `scripts\run_tests_and_bench.bat` $\rightarrow$ tạo `Output\windows\benchmarks\benchmark_results.csv` (720 dòng, 14 cột, `ops_per_block=128/1/1`, `data_seed=0x9e3779b97f4a7c15`).
2. Trên **Ubuntu**: chạy `./scripts/run_tests_and_bench.sh` $\rightarrow$ tạo `Output/ubuntu/benchmarks/benchmark_results.csv` (720 dòng, 14 cột, cùng `data_seed=0x9e3779b97f4a7c15`).
3. Đối chiếu `bench_1MB_sha256` trong `Output/windows/logs/hardware.txt` và `Output/ubuntu/logs/hardware.txt`: cả hai phải bằng `f29fb072131fcfc725b5ec446ad19960b2b1b4fd78a3cbf5867009111fe602e0`.
4. Copy cả hai tệp `benchmark_results.csv` về cùng workspace và chạy **1 lệnh duy nhất**:
   ```bash
   python scripts/plot_bench.py --out-dir Output/windows/benchmarks --sync-docs-images ../docs/image/lab4
   ```
   (Hoặc chạy `jupyter nbconvert --to notebook --execute notebooks/lab4_benchmark_analysis.ipynb --inplace`.)
5. Lấy số liệu mới từ `Output/windows/benchmarks/statistical_summary.csv`, `latency_ms.csv`, `sha2_vs_sha3_ratios.csv`, `stream_vs_mmap.csv`, và `cpu_utilization.csv` để cập nhật các bảng ở Chương 7 trong [docs/report.md](file:///D:/UIT/NT219/crypto-labs/lab4/docs/report.md).

### 3.2. Xử lý lỗi thường gặp (Troubleshooting)

| Nền tảng | Triệu chứng / Lỗi | Nguyên nhân & Cách khắc phục |
| :--- | :--- | :--- |
| **Windows & Ubuntu** | `Could NOT find CryptoPP` hoặc `OpenSSL` | Kiểm tra đường dẫn thư viện trong `CMakeLists.txt` (`D:/UIT/NT219/libs/...` trên Windows; `~/Desktop/nt219lib/...` hoặc `/usr` trên Ubuntu). Xóa thư mục `build_*` rồi cấu hình lại. |
| **Windows** | `hashtool.exe` báo thiếu `libcrypto-3-x64.dll` | Thêm `D:\UIT\NT219\libs\openssl\msvc\bin` (hoặc `\gcc\bin`) vào `PATH` hoặc copy DLL vào cùng thư mục `.exe`. |
| **Windows** | `WARNING: legacy CSV schema` khi chạy `plot_bench.py` | Một hoặc cả hai tệp `benchmark_results.csv` vẫn là dữ liệu đo cũ (9 cột). Hãy chạy lại `run_tests_and_bench.bat` / `.sh` để sinh CSV 14 cột mới. |
| **Windows** | Kết nối `curl.exe` tới Apache TLS 1.3 báo `SEC_E_ILLEGAL_MESSAGE` | Giới hạn của Windows Schannel trên một số cấu hình cipher/ALPN cục bộ; dùng `openssl s_client` trong `pki_tls\tls_check.bat` để xác minh bắt tay TLS 1.3 và HTTP 200 OK. |
| **Ubuntu** | `scripts/run_tests_and_bench.sh` lỗi `\r: command not found` | Tệp bị chuyển sang CRLF nếu mở/lưu bằng trình soạn thảo Windows. Chạy `sed -i 's/\r$//' scripts/run_tests_and_bench.sh`. |
| **Ubuntu** | `cpupower` báo không hỗ trợ trong VM | Nếu chạy trong máy ảo không có `cpufreq`, ghim power profile ở host và ghi rõ trạng thái `scaling_governor: n/a` trong báo cáo. |
| **Cả hai OS** | `ModuleNotFoundError: No module named 'seaborn'` | `scripts/plot_bench.py` và notebook mới **đã gỡ bỏ hoàn toàn phụ thuộc `seaborn`**, chỉ cần `numpy`, `pandas`, `matplotlib` (và `scipy` tùy chọn). |
