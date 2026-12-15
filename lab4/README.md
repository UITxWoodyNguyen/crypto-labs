# Lab 4 — Hash Functions, X.509 Certificate Verification, TLS 1.3 & Educational Attacks

This C++17 lab builds two executables:
- `hashtool`: SHA-2 (`sha224/256/384/512`), SHA-3 (`sha3-224/256/384/512`), SHAKE XOF (`shake128/256`), NIST KAT (`82` vectors), X.509 v3 Canonical DER certificate verification (`cert-verify`), deterministic synthetic payload generation (`gen-data`), and adaptive-block constant-memory hash benchmarks (`stream` 1 MiB / `mmap` 256 MiB).
- `length_extension_demo`: offline educational demonstration of SHA-256 length-extension attacks against naive `SHA256(key || message)` with HMAC-SHA256 / SHA3-256 verification.

The repository-wide dependency map is in the [root README](../README.md), and the full technical analysis is in the master report ([../docs/report.tex](../docs/report.tex), [../docs/NT219_Report.pdf](../docs/NT219_Report.pdf)).

---

## CLI Quick Reference (`hashtool` & `length_extension_demo`)

```text
hashtool hash --algo sha256 (--in FILE | --text "...") [--out FILE]
hashtool hash --algo shake256 (--in FILE | --text "...") --outlen N
hashtool cert-verify --cert FILE [--issuer FILE] [--out report.json]
hashtool gen-data --size 1048576 --out 1MB.bin [--seed 0x9e3779b97f4a7c15]
hashtool bench --algo sha256 --in FILE [--io stream|mmap] [--runs 30] [--ops-per-block N] [--data-seed HEX] [--csv FILE]
hashtool --kat tests/vectors/nist_hash_vectors.json
hashtool --list-algos
length_extension_demo selftest --out-dir Output/<os>/attacks/length_extension
```

Use `hashtool --help` for encodings, legacy-algorithm flags (`--allow-legacy` for MD5/SHA-1), and exit codes. `length_extension_demo selftest` runs offline using a random test key and does not contact Apache.

---

## Giao Thức Benchmark Chuẩn Hóa & Kiến Trúc Công Cụ

1. **Định nghĩa `operation` và `ops_per_block` thích nghi:**
   - 1 **operation** = 1 lần băm trọn vẹn toàn bộ tệp (`open -> stream/mmap -> hash -> finalize`).
   - `hashtool bench` tự động chọn số ops mỗi block theo mục tiêu $\approx 128\text{ MiB/block}$, kẹp trong `[1, 1000]`:
     $$\text{ops\_per\_block} = \text{clamp}\!\left(\left\lfloor \frac{128\text{ MiB}}{\text{size\_bytes}} \right\rfloor,\ 1,\ 1000\right)$$
     - Tệp $\le 128\text{ KiB}$ $\rightarrow$ `1000 ops/block`
     - `1MB` ($1{,}048{,}576\text{ B}$) $\rightarrow$ **`128 ops/block`** (`128 MiB/block`, triệt tiêu sai số lượng tử hóa `GetProcessTimes` 15.625 ms trên Windows)
     - `100MB` / `1GB` $\rightarrow$ **`1 op/block`**
     *(Ghi đè thủ công bằng `--ops-per-block N` hoặc biến môi trường `OPS_PER_BLOCK`.)*
2. **Dữ liệu tổng hợp đồng nhất giữa Windows và Linux:**
   - Cả hai script `run_tests_and_bench.bat` và `run_tests_and_bench.sh` đều tạo payload bằng:
     `hashtool gen-data --size <bytes> --seed 0x9e3779b97f4a7c15 --out <file>`
   - Giá trị kiểm chứng chuẩn cho dữ liệu `1MB` (seed `0x9e3779b97f4a7c15`, chỉ dùng cho benchmark, không dùng làm khóa/IV/nonce):
     `SHA-256 = f29fb072131fcfc725b5ec446ad19960b2b1b4fd78a3cbf5867009111fe602e0`
3. **Định dạng CSV 14 cột của `hashtool bench`:**
   ```text
   os,algorithm,io_mode,size_label,size_bytes,ops_per_block,block_bytes,run_id,block_elapsed_ms,elapsed_ms,throughput_mbps,cpu_ms,warmup_sec,data_seed
   ```
   - `block_elapsed_ms`: tổng thời gian thực của cả block (`ops_per_block` lần băm); `elapsed_ms = block_elapsed_ms / ops_per_block`; `throughput_mbps = block_bytes / 1048576 / block_elapsed_s`; `cpu_ms = block_cpu_ms / ops_per_block`.
4. **Thống kê & Biểu đồ (Error Bars = 95% Student-t CI):**
   - `scripts/plot_bench.py` và `notebooks/lab4_benchmark_analysis.ipynb` tính chính xác `mean`, `median`, `std`, `ci95_low`, `ci95_high`, `ci95_halfwidth` theo phân phối **Student-t** ($N \ge 30$, $t_{0.975, 29} \approx 2.0452$) và vẽ 3 biểu đồ 300 DPI kèm error bars 95% CI.

> **Lưu ý:** `scripts/run_tests_and_bench.bat` và `scripts/run_tests_and_bench.sh` là script tạo bằng chứng toàn diện (không phải build script), ghi đè vào `Output/<OS>/`. Đặt biến `OS_DIR` sang thư mục mới nếu muốn giữ nguyên kết quả đã lưu.

---

## Hướng Dẫn Trên Windows 10/11 (MSVC & MinGW-w64)

Mọi lệnh mặc định chạy từ thư mục `lab4\` (ví dụ: `D:\UIT\NT219\crypto-labs\lab4`).

### 1. Công cụ và thư viện yêu cầu
- **CMake >= 3.20** và **Git** (Catch2 v3.5.3 resolved local or fetched on first configure).
- **Trình biên dịch:** **MSVC** (Visual Studio 2022/2026) hoặc **MinGW-w64 GCC** (MSYS2 UCRT64/MinGW64).
- **Thư viện:** Crypto++ (`D:/UIT/NT219/libs/cryptopp` qua `../cmake/FindCryptoPP.cmake`), OpenSSL (`D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}`).
- **Python 3** (vẽ biểu đồ): `pip install numpy pandas matplotlib scipy` (`plot_bench.py` có bảng tra Student-t dự phòng nếu thiếu `scipy`).

### 2. Biên dịch (Build) & Chạy CTest

#### Cách A: MSVC (khuyên dùng cho `run_tests_and_bench.bat`)
Mở **x64 Native Tools Command Prompt** hoặc PowerShell đã có `cmake`:
```powershell
cd D:\UIT\NT219\crypto-labs\lab4
cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_msvc --config Release
ctest --test-dir build_windows_msvc -C Release --output-on-failure
.\build_windows_msvc\Release\lab4_tests.exe
```

#### Cách B: MinGW-w64 GCC
```powershell
cd D:\UIT\NT219\crypto-labs\lab4
cmake -S . -B build_windows_gcc -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_gcc -j
ctest --test-dir build_windows_gcc --output-on-failure
```

### 3. Chạy bộ kiểm thử & Benchmark tự động (`scripts\run_tests_and_bench.bat`)
1. Ghim Power Plan về **High performance**:
   ```powershell
   powercfg /setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c
   powercfg /getactivescheme
   ```
2. Chạy đầy đủ kiểm thử + benchmark ($N = 30$, warm-up $2\text{ s}$, `1MB`, `100MB`, `1GB`, 720 hàng CSV — mất khoảng 20–30 phút):
   ```bat
   cd D:\UIT\NT219\crypto-labs\lab4
   scripts\run_tests_and_bench.bat
   ```
- **Tùy chọn biến môi trường:**
  - Smoke test nhanh (bỏ qua 1 GiB): `set QUICK=1 & set RUNS=5 & set OS_DIR=Output\windows_smoke & scripts\run_tests_and_bench.bat`
  - Không ghi đè `Output\windows`: `set OS_DIR=Output\windows_new & scripts\run_tests_and_bench.bat`
  - Dùng MinGW GCC: `set BIN_DIR=build_windows_gcc & scripts\run_tests_and_bench.bat`
  - Ép seed hoặc ops: `set DATA_SEED=0x9e3779b97f4a7c15` / `set OPS_PER_BLOCK=128`

### 4. Chạy thủ công từng lệnh CLI trên Windows
```powershell
cd D:\UIT\NT219\crypto-labs\lab4
$BIN = ".\build_windows_msvc\Release\hashtool.exe"

& $BIN hash --algo sha256 --text "NT219 Lab 4"
& $BIN hash --algo shake256 --text "NT219" --outlen 64

& $BIN gen-data --size 1048576 --seed 0x9e3779b97f4a7c15 --out 1MB.bin
& $BIN hash --algo sha256 --in 1MB.bin
# Kỳ vọng: f29fb072131fcfc725b5ec446ad19960b2b1b4fd78a3cbf5867009111fe602e0  1MB.bin

& $BIN bench --algo sha256 --in 1MB.bin --io mmap --runs 30 --warmup-sec 2 `
  --data-seed 0x9e3779b97f4a7c15 --size-label 1MB --os-label windows --csv bench_test.csv

& $BIN --kat tests\vectors\nist_hash_vectors.json
& $BIN cert-verify --cert path\to\server.crt --issuer path\to\ca.crt
.\build_windows_msvc\Release\length_extension_demo.exe selftest --out-dir Output\windows\attacks\length_extension
```

### 5. Triển khai Apache HTTPS (TLS 1.3) trên Windows
*(Giải nén Apache Lounge 2.4 vào `C:\Apache24` và mở Command Prompt **Run as Administrator**)*:
```bat
cd D:\UIT\NT219\crypto-labs\lab4
pki_tls\install_apache_tls.bat C:\Apache24
"C:\Apache24\bin\httpd.exe" -k install
"C:\Apache24\bin\httpd.exe" -k start
pki_tls\tls_check.bat C:\Apache24 localhost 443
```

### 6. Tạo bảng thống kê & Biểu đồ trên Windows
```powershell
cd D:\UIT\NT219\crypto-labs\lab4
python scripts\plot_bench.py --out-dir Output\windows\benchmarks --sync-docs-images ..\docs\image\lab4
```

---

## Hướng Dẫn Trên Ubuntu LTS (GCC & Clang)

Mọi lệnh chạy từ thư mục `lab4/`. Giữ nguyên chữ hoa của `Output/ubuntu` trên Linux.

### 1. Cài đặt công cụ & thư viện
```bash
sudo apt update
sudo apt install -y build-essential cmake g++ clang git libssl-dev \
    libcrypto++-dev apache2 openssl linux-tools-common \
    python3 python3-numpy python3-pandas python3-matplotlib python3-scipy
```
*(Truyền `-DOPENSSL_ROOT_DIR=/usr` khi cấu hình CMake nếu dùng OpenSSL hệ thống thay cho `~/Desktop/nt219lib/openssl/{gcc,clang}`.)*

### 2. Biên dịch (Build) & Chạy CTest
```bash
cd ~/crypto-labs/lab4
# GCC (mặc định cho run_tests_and_bench.sh)
cmake -S . -B build_ubuntu_gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_gcc --parallel
ctest --test-dir build_ubuntu_gcc --output-on-failure
./build_ubuntu_gcc/lab4_tests

# Hoặc Clang:
cmake -S . -B build_ubuntu_clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_clang --parallel
ctest --test-dir build_ubuntu_clang --output-on-failure
```

### 3. Ghim CPU Governor & Chạy bộ kiểm thử + Benchmark (`scripts/run_tests_and_bench.sh`)
```bash
sudo cpupower frequency-set -g performance
# Hoặc:
echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor
cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor

cd ~/crypto-labs/lab4
chmod +x scripts/run_tests_and_bench.sh pki_tls/*.sh
./scripts/run_tests_and_bench.sh
```
Tùy chọn:
- Smoke test nhanh: `QUICK=1 RUNS=5 OS_DIR=Output/ubuntu_smoke ./scripts/run_tests_and_bench.sh`
- Chạy kèm MD5 Collision: `MD5_FASTCOLL=/path/to/md5_fastcoll ./scripts/run_tests_and_bench.sh`
- Dùng bản Clang: `BUILD_DIR=build_ubuntu_clang OS_DIR=Output/ubuntu_clang ./scripts/run_tests_and_bench.sh`

### 4. Kiểm chứng dữ liệu tổng hợp & CLI trên Ubuntu
```bash
cd ~/crypto-labs/lab4
BIN=./build_ubuntu_gcc/hashtool

$BIN gen-data --size 1048576 --seed 0x9e3779b97f4a7c15 --out /tmp/1MB.bin
$BIN hash --algo sha256 --in /tmp/1MB.bin
# Khớp với Windows: f29fb072131fcfc725b5ec446ad19960b2b1b4fd78a3cbf5867009111fe602e0

$BIN bench --algo sha256 --in /tmp/1MB.bin --io mmap --runs 30 --warmup-sec 2 \
  --data-seed 0x9e3779b97f4a7c15 --size-label 1MB --os-label ubuntu --csv /tmp/bench.csv

$BIN --kat tests/vectors/nist_hash_vectors.json
./build_ubuntu_gcc/length_extension_demo selftest --out-dir Output/ubuntu/attacks/length_extension
```

### 5. Triển khai Apache HTTPS (cổng 8443) & Demo MD5 Collision trên Ubuntu
```bash
cd ~/crypto-labs/lab4
bash pki_tls/gen_local_pki.sh
bash pki_tls/apache_linux_demo.sh start
bash pki_tls/tls_check.sh localhost 8443 pki_tls/out/ca.crt Output/ubuntu/test_results/tls_verification.log
bash pki_tls/apache_linux_demo.sh stop
```
Demo MD5 Collision (`hashclash` / `md5_fastcoll`):
```bash
git clone https://github.com/cr-marcstevens/hashclash ~/hashclash && cd ~/hashclash && ./build.sh
cd ~/crypto-labs/lab4
python3 attacks/md5_collision/make_md5_collision_demo.py \
  --fastcoll ~/hashclash/bin/md5_fastcoll \
  --out-dir Output/ubuntu/attacks/md5_collision \
  --hashtool ./build_ubuntu_gcc/hashtool
```

### 6. Vẽ biểu đồ & Xuất bảng thống kê trên Ubuntu
```bash
cd ~/crypto-labs/lab4
python3 scripts/plot_bench.py --out-dir Output/ubuntu/benchmarks --sync-docs-images ../docs/image/lab4
```

---

## Đồng Bộ Số Liệu Chéo Hai OS & Xử Lý Sự Cố

### Quy trình đồng bộ sau khi chạy trên cả 2 OS
1. Đảm bảo có cả `Output/windows/benchmarks/benchmark_results.csv` và `Output/ubuntu/benchmarks/benchmark_results.csv` (mỗi tệp 720 dòng, 14 cột, `ops_per_block=128/1/1`, `data_seed=0x9e3779b97f4a7c15`).
2. Đối chiếu `bench_1MB_sha256` trong `Output/windows/logs/hardware.txt` và `Output/ubuntu/logs/hardware.txt` đều bằng `f29fb072131fcfc725b5ec446ad19960b2b1b4fd78a3cbf5867009111fe602e0`.
3. Chạy `python scripts/plot_bench.py --out-dir Output/windows/benchmarks --sync-docs-images ../docs/image/lab4` (hoặc `jupyter nbconvert --to notebook --execute notebooks/lab4_benchmark_analysis.ipynb --inplace`).
4. Cập nhật số liệu mới từ `statistical_summary.csv`, `latency_ms.csv`, `sha2_vs_sha3_ratios.csv`, `stream_vs_mmap.csv`, và `cpu_utilization.csv` vào báo cáo tổng ([../docs/report.tex](../docs/report.tex)).

### Xử lý lỗi thường gặp (Troubleshooting)

| Nền tảng | Triệu chứng / Lỗi | Nguyên nhân & Cách khắc phục |
| :--- | :--- | :--- |
| **Windows & Ubuntu** | `Could NOT find CryptoPP` hoặc `OpenSSL` | Kiểm tra đường dẫn thư viện trong `CMakeLists.txt` (`D:/UIT/NT219/libs/...` trên Windows; `~/Desktop/nt219lib/...` hoặc `/usr` trên Ubuntu). Xóa `build_*` rồi cấu hình lại. |
| **Windows** | `hashtool.exe` báo thiếu `libcrypto-3-x64.dll` | Thêm `D:\UIT\NT219\libs\openssl\msvc\bin` (hoặc `\gcc\bin`) vào `PATH` hoặc copy DLL vào cùng thư mục `.exe`. |
| **Windows** | `WARNING: legacy CSV schema` khi chạy `plot_bench.py` | Một hoặc cả hai tệp `benchmark_results.csv` là dữ liệu đo cũ (9 cột). Chạy lại `run_tests_and_bench.bat` / `.sh` để sinh CSV 14 cột mới. |
| **Windows** | `curl.exe` tới Apache TLS 1.3 báo `SEC_E_ILLEGAL_MESSAGE` | Giới hạn của Windows Schannel trên cấu hình cipher/ALPN cục bộ; dùng `openssl s_client` trong `pki_tls\tls_check.bat`. |
| **Ubuntu** | `scripts/run_tests_and_bench.sh` lỗi `\r: command not found` | Chạy `sed -i 's/\r$//' scripts/run_tests_and_bench.sh`. |
| **Ubuntu** | `cpupower` báo không hỗ trợ trong VM | Ghim power profile ở host và ghi rõ trạng thái `scaling_governor: n/a` trong báo cáo. |
| **Cả hai OS** | `ModuleNotFoundError: No module named 'seaborn'` | `scripts/plot_bench.py` và notebook đã gỡ bỏ hoàn toàn `seaborn`; chỉ cần `numpy`, `pandas`, `matplotlib` (và `scipy` tùy chọn). |
