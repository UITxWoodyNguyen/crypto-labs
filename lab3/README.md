# Lab 3 — RSA-OAEP and Hybrid Encryption (`rsatool`)

This C++17 lab provides the `rsatool` CLI for RSA-OAEP using SHA-256/MGF1 and automatic hybrid encryption with AES-256-GCM (Digital Envelope) for larger messages, along with full Catch2 unit/negative tests, KATs, hardware metadata capture, synchronized benchmarking (`N = 100`), and 95% Student-t CI plotting across **Windows** and **Ubuntu LTS**.

The repository-wide dependency map is in the [root README](../README.md), and the detailed analysis is in the master report ([../docs/report.tex](../docs/report.tex), [../docs/NT219_Report.pdf](../docs/NT219_Report.pdf)).

---

## CLI Quick Reference

Show all options with `rsatool --help`. Main commands:

```text
rsatool keygen --bits 3072|4096 --pub pub.pem --priv priv.pem
rsatool encrypt (--in FILE | --text "...") --pub pub.pem [--out FILE] [--label L]
rsatool decrypt (--in FILE | --text "...") --priv priv.pem [--out FILE] [--label L]
rsatool bench   [--what rsa|hybrid|all] [--bits 3072|4096|both]
                [--runs 100] [--keygen-runs 100] [--rsa-block 100] [--hybrid-block 0]
                [--warmup 1.0] [--keygen-warmup 1.0] [--csv FILE] [--hw-json hw.json]
rsatool --kat tests/vectors/rsa_oaep_vectors.json
```

Messages within the RSA-OAEP plaintext limit (`318 B` for RSA-3072, `446 B` for RSA-4096) use direct RSA-OAEP encryption; larger inputs automatically wrap a 256-bit DEK in an AES-256-GCM envelope. Keep generated private keys protected.

---

## Giao Thức Benchmark Đồng Bộ ($N = 100$)

1. **Chính sách `ops/block` không chia nhỏ thao tác (Unchunked Operations):**
   - Mọi phép đo **RSA-OAEP** (`32 B`) và **AES-256-GCM / Hybrid** (`1 KiB`, `1 MiB`, `100 MiB`) luôn chạy trên **trọn vẹn thao tác/payload** (không chia nhỏ/chunk).
   - `RSA keygen`: `1 op/block` (`--keygen-runs 100`).
   - `RSA-OAEP enc/dec`: `100 ops/block` (`--rsa-block 100`).
   - `AES-256-GCM / Hybrid`: mặc định `--hybrid-block 0` dùng hàm `hybrid_block_for()` mục tiêu $\approx 128\text{ MiB/block}$ kẹp trong `[1, 1000]`:
     - `1 KiB` $\rightarrow$ **`1000 ops/block`**
     - `1 MiB` $\rightarrow$ **`128 ops/block`**
     - `100 MiB` $\rightarrow$ **`1 op/block`**
     *(Có thể ghi đè số ops cố định bằng `--hybrid-block N` hoặc biến môi trường `HYBRID_BLOCK`.)*
2. **Warm-up cho RSA Keygen (`--keygen-warmup`):**
   - Mặc định đặt **`--keygen-warmup 1.0`** (chạy tối thiểu 1 lần sinh khóa làm nóng OpenSSL provider/DRBG và xung nhịp CPU trước khi đo; vẫn có thể truyền `--keygen-warmup 0` nếu cần khảo sát riêng hiệu ứng cold-start).
3. **Đồng bộ $N = 100$ trên toàn hệ thống:**
   - Mã nguồn C++, `scripts/bench.bat`, `scripts/bench.sh`, `notebooks/lab3_eval.ipynb`, CSV và báo cáo tổng ([../docs/report.tex](../docs/report.tex)) đều đồng bộ mặc định **`N = 100`** (`--runs 100 --keygen-runs 100`).
4. **Metadata phần cứng & môi trường đầy đủ (`hardware.json`):**
   - Tự động thu thập: **CPU, threads, RAM, loại ổ đĩa (`storage_type`: NVMe/SSD/HDD), Compiler + `compiler_flags`, `build_type`, OpenSSL version, và `power_plan_or_governor`**, xuất ra màn hình và tệp JSON qua `--hw-json`.
5. **Error bars 95% Student-t CI trên toàn bộ 7 biểu đồ:**
   - `scripts/plot_bench.py` và `notebooks/lab3_eval.ipynb` vẽ error bars 95% CI cho cả 4 đồ thị đơn OS và 3 đồ thị so sánh chéo OS (dùng lan truyền sai số bậc nhất cho tỷ số).

---

## Hướng Dẫn Từng Bước Trên Windows 10/11 (MSVC & MinGW-w64)

Thực hiện mọi lệnh từ thư mục `lab3\` (ví dụ: `D:\UIT\NT219\crypto-labs\lab3`).

### Bước 1: Kiểm tra công cụ & thư viện
- **CMake >= 3.20**, **Git** (để Catch2 v3.5.3 tải lần đầu qua FetchContent).
- **Trình biên dịch:** MSVC (Visual Studio 2022/2026 — chạy từ *x64 Native Tools Command Prompt* hoặc PowerShell có `cl.exe`) hoặc MinGW-w64 GCC (`g++.exe`, `mingw32-make.exe`).
- **Thư viện:** Crypto++ (`D:/UIT/NT219/libs/cryptopp`), OpenSSL (`D:/UIT/NT219/libs/openssl/{msvc,gcc,clang}`).
- **Python 3:** `pip install numpy pandas matplotlib` (tùy chọn thêm `jupyter` nếu chạy notebook).

### Bước 2: Biên dịch (Build) & Chạy CTest

#### Cách A: Dùng script có sẵn
```bat
cd D:\UIT\NT219\crypto-labs\lab3
scripts\build_windows_msvc.bat
```
Hoặc với MinGW-w64:
```bat
scripts\build_windows_mingw.bat
```

#### Cách B: CMake thủ công
```powershell
cd D:\UIT\NT219\crypto-labs\lab3
cmake -S . -B build_windows_msvc -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build_windows_msvc --config Release
ctest --test-dir build_windows_msvc -C Release --output-on-failure
```
> **Kết quả kỳ vọng:** `100% tests passed, 0 tests failed out of 26` (Catch2 tests + `kat_runner`).

### Bước 3: Chạy KAT & Demo kiểm thử CLI
```bat
cd D:\UIT\NT219\crypto-labs\lab3
.\build_windows_msvc\Release\rsatool.exe --kat tests\vectors\rsa_oaep_vectors.json --verbose
scripts\demo.bat build_windows_msvc
```
*(Kết quả demo lưu tại `Output\windows\demo\`.)*

### Bước 4: Sử dụng CLI thủ công (ví dụ nhanh)
```powershell
cd D:\UIT\NT219\crypto-labs\lab3
$BIN = ".\build_windows_msvc\Release\rsatool.exe"
mkdir work -Force

# 1. Sinh cặp khóa RSA-3072 (tự lưu PEM, DER và keys_metadata.json)
& $BIN keygen --bits 3072 --pub work\pub.pem --priv work\priv.pem

# 2. Mã hóa trực tiếp RSA-OAEP (<= 318 bytes) kèm nhãn
& $BIN encrypt --pub work\pub.pem --text "NT219 Lab 3" --label "CTX" --out work\ct.bin
& $BIN decrypt --priv work\priv.pem --in work\ct.bin --label "CTX"

# 3. Mã hóa lai Hybrid tự động (> 318 bytes)
python -c "open('work/big.bin','wb').write(b'A'*1048576)"
& $BIN encrypt --pub work\pub.pem --in work\big.bin --out work\env.json --verbose
& $BIN decrypt --priv work\priv.pem --in work\env.json --out work\big.dec
```

### Bước 5: Ghim Power Plan & Chạy Benchmark đồng bộ ($N = 100$)
1. Đặt Windows Power Plan sang **High performance** và cắm nguồn sạc:
   ```powershell
   powercfg /setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c
   powercfg /getactivescheme
   ```
2. Chạy script benchmark (xuất `Output\windows\csv\hardware.json`, `bench_windows_msvc.csv` và `Output\windows\logs\bench.log`; sao lưu trước nếu muốn giữ kết quả cũ):
   ```bat
   cd D:\UIT\NT219\crypto-labs\lab3
   scripts\bench.bat build_windows_msvc
   ```
   > **Tùy chọn biến môi trường cho `bench.bat`:**
   > - Test nhanh quy trình (không dùng cho báo cáo): `set RUNS=5 & set KEYGEN_RUNS=5 & set RSA_BLOCK=10 & set WARMUP=0.2 & set KEYGEN_WARMUP=0.2 & scripts\bench.bat`
   > - Chạy với MinGW build: `scripts\bench.bat build_windows_gcc`
3. Kiểm tra `Output\windows\csv\hardware.json` và `Output\windows\csv\bench_windows_msvc.csv` đã có đủ `storage_type`, `compiler_flags`, `power_plan_or_governor`, `warmup_sec=1`, và `n=100`.

### Bước 6: Vẽ toàn bộ 7 biểu đồ kèm Error Bars 95% CI
```powershell
cd D:\UIT\NT219\crypto-labs\lab3
python scripts\plot_bench.py --sync-docs-images ..\docs\image\lab3
```
Các tệp ảnh được tạo tại `Output\windows\plots\` và đồng bộ sang `docs\image\lab3\`:
- `rsa_latency_3072_vs_4096.png`
- `hybrid_latency_vs_size.png`
- `throughput_vs_size.png`
- `hybrid_overhead_ratio.png`
- `cross_os_rsa_latency.png`, `cross_os_throughput.png`, `cross_os_latency_ratio.png` *(khi có cả CSV Ubuntu)*

---

## Hướng Dẫn Từng Bước Trên Ubuntu LTS (GCC & Clang)

Thực hiện mọi lệnh từ thư mục `lab3/` (ví dụ: `~/crypto-labs/lab3`). Lưu ý giữ nguyên chữ hoa của `Output/ubuntu/`.

### Bước 1: Cài đặt công cụ & thư viện
```bash
sudo apt update
sudo apt install -y build-essential cmake g++ clang git libssl-dev \
    libcrypto++-dev linux-tools-common \
    python3 python3-numpy python3-pandas python3-matplotlib
```
*(Theo `CMakeLists.txt`, OpenSSL được tìm trong `~/Desktop/nt219lib/openssl/{gcc,clang}` hoặc hệ thống nếu truyền `-DOPENSSL_ROOT_DIR=/usr`.)*

### Bước 2: Biên dịch (Build) & Chạy CTest
```bash
cd ~/crypto-labs/lab3

# GCC (khuyên dùng cho benchmark chính)
bash scripts/build_linux.sh gcc

# Hoặc Clang:
bash scripts/build_linux.sh clang
```
Nếu chạy CMake thủ công:
```bash
cmake -S . -B build_ubuntu_gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_gcc --parallel
ctest --test-dir build_ubuntu_gcc --output-on-failure
```

### Bước 3: Chạy KAT & Demo kiểm thử CLI
```bash
cd ~/crypto-labs/lab3
./build_ubuntu_gcc/rsatool --kat tests/vectors/rsa_oaep_vectors.json --verbose
bash scripts/demo.sh build_ubuntu_gcc
```

### Bước 4: Ghim CPU Governor & Chạy Benchmark đồng bộ ($N = 100$)
1. Đặt CPU governor về `performance`:
   ```bash
   sudo cpupower frequency-set -g performance
   # Hoặc:
   echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor
   cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
   ```
2. Chạy script benchmark (xuất `Output/ubuntu/csv/hardware.json`, `bench_ubuntu_gcc.csv`, và `Output/ubuntu/logs/bench.log`):
   ```bash
   cd ~/crypto-labs/lab3
   chmod +x scripts/bench.sh scripts/build_linux.sh scripts/demo.sh
   ./scripts/bench.sh build_ubuntu_gcc
   ```
   *(Để test nhanh: `RUNS=5 KEYGEN_RUNS=5 RSA_BLOCK=10 WARMUP=0.2 KEYGEN_WARMUP=0.2 ./scripts/bench.sh build_ubuntu_gcc`.)*

### Bước 5: Vẽ biểu đồ trên Ubuntu
```bash
cd ~/crypto-labs/lab3
python3 scripts/plot_bench.py --sync-docs-images ../docs/image/lab3
```

---

## Đồng Bộ Kết Quả Chéo OS, Chạy Notebook & Xử Lý Lỗi

### Gộp số liệu Windows ↔ Ubuntu & Cập nhật Báo cáo
1. Đảm bảo có cả hai bộ kết quả trong `lab3/`:
   - `Output/windows/csv/bench_windows_msvc.csv` + `Output/windows/csv/hardware.json`
   - `Output/ubuntu/csv/bench_ubuntu_gcc.csv` + `Output/ubuntu/csv/hardware.json`
2. Chạy lại script tổng hợp & vẽ biểu đồ từ `lab3/`:
   ```bash
   python scripts/plot_bench.py --sync-docs-images ../docs/image/lab3
   ```
   *(Cập nhật `Output/windows/csv/cross_os_comparison.csv`, `cross_os_summary.csv`, `hybrid_overhead.csv`, tất cả PNG trong `Output/*/plots/` và `../docs/image/lab3/`.)*
3. *(Tùy chọn)* Chạy trọn bộ notebook:
   ```bash
   jupyter nbconvert --to notebook --execute notebooks/lab3_eval.ipynb --inplace
   ```
4. Đối chiếu số liệu mới để cập nhật báo cáo tổng ([../docs/report.tex](../docs/report.tex)).

### Xử lý lỗi thường gặp (Troubleshooting)

| Nền tảng | Triệu chứng | Nguyên nhân & Cách khắc phục |
| :--- | :--- | :--- |
| **Windows** | `ERROR: run from an x64 Visual Studio Developer Command Prompt` | Mở *x64 Native Tools Command Prompt for VS* (hoặc nạp `vcvars64.bat`) trước khi chạy `scripts\build_windows_msvc.bat`. |
| **Windows** | `rsatool.exe` báo thiếu `libcrypto-3-x64.dll` | Thêm `D:\UIT\NT219\libs\openssl\msvc\bin` (hoặc `\gcc\bin`) vào `PATH` hoặc copy DLL vào cạnh `rsatool.exe`. |
| **Ubuntu** | `scripts/bench.sh: line ...: $'\r': command not found` | Tệp bị dính CRLF khi chỉnh trên Windows; chạy `sed -i 's/\r$//' scripts/bench.sh`. |
| **Ubuntu** | `Could NOT find OpenSSL` / `CryptoPP` | Kiểm tra `~/Desktop/nt219lib/...` hoặc truyền `-DOPENSSL_ROOT_DIR=/usr`, xóa `build_ubuntu_*` rồi build lại. |
| **Cả hai OS** | Chỉ thấy 4 đồ thị đơn OS, không có 3 đồ thị `cross_os_*` | Cần có ít nhất 2 tệp khớp mẫu `Output/*/csv/bench_<os>_<compiler>.csv` (ví dụ cả Windows và Ubuntu) rồi chạy lại `scripts/plot_bench.py`. |
