# Hướng dẫn Toàn diện Lab 2 — AES-128 CTR (Windows & Ubuntu)

Tài liệu này tổng hợp các chỉnh sửa giao thức benchmark **v2** của **Lab 2** (`lab2/`) và hướng dẫn chi tiết từng bước để biên dịch, kiểm thử, chạy lại benchmark, vẽ biểu đồ có error bar 95% Student-t CI và đối chiếu số liệu trên cả **Ubuntu** và **Windows** mà vẫn **bảo toàn toàn bộ CSV baseline (v1)**.

---

## 1. Tóm tắt các điểm đã chuẩn hóa ở bản sửa (v2)

| Thành phần | Vấn đề trước đây (v1) | Cách xử lý đã áp dụng (v2) |
|---|---|---|
| `src/bench.hpp`, `src/bench.cpp` | Mặc định `ops = 0` dùng `target_sec = 0.25` để tự cân chỉnh theo throughput từng backend, dẫn đến `ops/run` khác nhau giữa các implementation và có thể `< 1000` ngay cả trên buffer nhỏ (ví dụ trên 1 MiB: `sbox-table` 10 ops, `ttable` 40 ops, `openssl` 857 ops). | Bổ sung hàm `default_ops_for_size(size)` tính `ops/run` **tất định theo kích thước payload** (mục tiêu ~16 MiB/lượt, clamp `[1, 1000]`): `<= 16 KiB -> 1000`, `64 KiB -> 256`, `1 MiB -> 16`, `100 MiB -> 1`, `1 GiB -> 1`. Đặt mặc định `target_sec = 0.0`, `runs = 100`; auto-calibration chỉ bật nếu truyền `--target-sec > 0`. Đồng thời in thêm thông tin RAM trên Windows (`GlobalMemoryStatusEx`) và CPU governor. |
| `CMakeLists.txt` | `AESP_BUILD_TYPE` / `AESP_BUILD_FLAGS` lấy theo `${CMAKE_BUILD_TYPE}` nên khi dùng generator đa cấu hình (Visual Studio MSVC) có thể trống hoặc lệch cấu hình build thực tế. | Chuyển sang generator expressions (`$<CONFIG>`, `$<CONFIG:Release>`, ...), đảm bảo log `# Build` luôn phản ánh đúng flags biên dịch Release/Debug trên cả MSVC và GCC/Clang. |
| `scripts/bench.sh`, `scripts/bench.bat` | Không truyền `--ops`, và case `1 MiB` chạy `500` lượt (vượt giới hạn khuyến nghị `30–100` lượt). Ngoài ra script ghi trực tiếp vào `Output/<os>/bench/`, có nguy cơ ghi đè CSV baseline cũ. | Chuẩn hóa khung lượt chạy `30–100` và truyền protocol thống nhất: `1 MiB` -> `--runs 100 --ops 16`; `100 MiB` -> `--runs 100 --ops 1`; `1 GiB` -> `--runs 30 --ops 1`; `--warmup 1.5`. Mặc định xuất ra `Output/<os>/bench_v2/` (có thể đổi bằng biến `OUT_DIR`), **giữ nguyên `Output/<os>/bench/` và `Output/compare/comparison.csv`** làm bằng chứng cho lần đo v1. |
| `tests/test_aes.cpp` | Chưa kiểm thử đơn vị quy tắc tính `ops/run` và giá trị mặc định của `BenchOptions`. | Bổ sung `TEST_CASE("Benchmark default_ops_for_size deterministic protocol", "[bench]")`. |

> [!NOTE]
> Với kích thước `1 MiB`, `ops/run = 16` tương ứng `16 MiB` xử lý mỗi lượt (`1.048.576` block AES-128). Nếu ép `ops/run = 1000` cho `1 MiB` trên backend `pure/sbox-table` (~45–57 MB/s), 100 lượt chạy sẽ mất hơn 35 phút chỉ cho riêng 1 cặp OS/implementation. Do đó giao thức v2 giữ tổng tải mỗi run hợp lý (`16` ops cho `1 MiB`), và vẫn hỗ trợ `--ops 1000` trên buffer `16 KiB` / `64 KiB` hoặc bất kỳ payload nào khi cần kiểm tra tường minh.

---

## 2. Hướng dẫn từng bước trên Ubuntu (Linux)

### Bước 1: Cài đặt công cụ và thư viện phụ thuộc

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build git libssl-dev \
    python3 python3-numpy python3-pandas python3-matplotlib
```

Nếu muốn đối chiếu thêm với **Crypto++** (tùy chọn):

```bash
sudo apt-get install -y libcrypto++-dev
```

### Bước 2: Cấu hình, build Release và chạy kiểm thử

Di chuyển vào thư mục `lab2/`:

```bash
cd /path/to/crypto-labs/lab2
```

Cách nhanh nhất qua script chuẩn của dự án:

```bash
chmod +x scripts/build_linux.sh scripts/bench.sh
./scripts/build_linux.sh gcc Release
```

Hoặc chạy thủ công từng bước bằng CMake:

```bash
cmake -S . -B build_ubuntu_gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build_ubuntu_gcc --parallel
ctest --test-dir build_ubuntu_gcc --output-on-failure
```

Kiểm tra nhanh CLI và bộ kiểm thử:

```bash
./build_ubuntu_gcc/aes_tests
./build_ubuntu_gcc/aestool --help
./build_ubuntu_gcc/aestool --kat kat/vectors.json
./build_ubuntu_gcc/aestool xval --ref openssl --cases 50
```

Yêu cầu đạt được: cả 3 suite CTest (`unit_tests`, `kat_runner`, `cli_end_to_end`) đều `Passed` 100%.

### Bước 3: Thiết lập môi trường đo công bằng (CPU Governor)

Trước khi chạy benchmark, cắm nguồn AC, đóng các ứng dụng nền nặng và đưa CPU governor về `performance`:

```bash
cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor
```

*(Trên VM/WSL2 không có `cpufreq`, hệ thống sẽ ghi nhận `Governor : unknown`; khi đó hãy đóng ứng dụng nền ở host Windows và giữ máy cắm sạc ở chế độ High performance).*

### Bước 4: Chạy Benchmark giao thức mới (v2)

Chạy script benchmark đã cập nhật:

```bash
./scripts/bench.sh
```

Mặc định script sẽ:
- Tạo thư mục `Output/ubuntu/bench_v2/` (không đụng vào `Output/ubuntu/bench/`).
- Chạy lần lượt:
  - `1MiB`: `--runs 100 --ops 16 --warmup 1.5` -> `Output/ubuntu/bench_v2/bench_ubuntu_1MiB.csv`
  - `100MiB`: `--runs 100 --ops 1 --warmup 1.5` -> `Output/ubuntu/bench_v2/bench_ubuntu_100MiB.csv`
  - `1GiB`: `--runs 30 --ops 1 --warmup 1.5` -> `Output/ubuntu/bench_v2/bench_ubuntu_1GiB.csv`
- Lưu toàn bộ log cấu hình phần cứng, compiler flags, governor và `# Protocol` vào `Output/ubuntu/bench_v2/bench_ubuntu.log`.

Nếu muốn kiểm chứng thêm case `ops/run = 1000` đúng nghĩa cho payload vừa L1 cache (`16 KiB`), chạy thêm lệnh tùy chọn:

```bash
./build_ubuntu_gcc/aestool bench --sizes 16KiB --runs 100 --ops 1000 --warmup 1.5 \
  --csv Output/ubuntu/bench_v2/bench_ubuntu_16KiB_1000ops.csv
```

### Bước 5: Vẽ biểu đồ đơn OS và đối chiếu với Windows

Vẽ biểu đồ throughput + 95% CI cho riêng Ubuntu v2:

```bash
python3 scripts/plot_bench.py \
  Output/ubuntu/bench_v2/bench_ubuntu_1MiB.csv \
  Output/ubuntu/bench_v2/bench_ubuntu_100MiB.csv \
  Output/ubuntu/bench_v2/bench_ubuntu_1GiB.csv \
  --out-prefix Output/ubuntu/bench_v2/plot_ubuntu
```

Sau khi đã có cả CSV từ Windows v2 (`Output/windows/bench_v2/`), chạy đối chiếu cross-OS vào thư mục riêng `Output/compare_v2/` để không ghi đè `Output/compare/`:

```bash
python3 scripts/compare.py \
  Output/ubuntu/bench_v2/bench_ubuntu_1MiB.csv \
  Output/ubuntu/bench_v2/bench_ubuntu_100MiB.csv \
  Output/ubuntu/bench_v2/bench_ubuntu_1GiB.csv \
  Output/windows/bench_v2/bench_windows_1MiB.csv \
  Output/windows/bench_v2/bench_windows_100MiB.csv \
  Output/windows/bench_v2/bench_windows_1GiB.csv \
  --out-dir Output/compare_v2
```

---

## 3. Hướng dẫn từng bước trên Windows (MSVC x64)

### Bước 1: Chuẩn bị môi trường

- Cài Visual Studio 2022/2026 (workload **Desktop development with C++**), CMake `>= 3.20`, Git.
- Cài OpenSSL cho Windows (ví dụ đặt tại `D:\UIT\NT219\libs\openssl\msvc`).
- Cài Python 3 kèm `numpy`, `pandas`, `matplotlib` (`pip install numpy pandas matplotlib`).

Mở **x64 Native Tools Command Prompt** (hoặc PowerShell đã nạp môi trường VS), đi tới thư mục `lab2\`:

```bat
cd /d D:\UIT\NT219\crypto-labs\lab2
```

### Bước 2: Cấu hình, build Release và chạy kiểm thử

Cách khuyến nghị bằng script chuẩn của dự án (chạy trong **x64 Native Tools Command Prompt** cho `msvc`, hoặc shell có `g++`/`clang++` trong `PATH`):

```bat
scripts\build_windows.bat msvc
:: Hoặc với MinGW-w64 GCC / Clang trên Windows:
scripts\build_windows.bat gcc
scripts\build_windows.bat clang
```

Hoặc cấu hình và build thủ công bằng CMake cho MSVC:

```bat
cmake -S . -B build_windows_msvc -G "Visual Studio 18 2026" -A x64 -DOPENSSL_ROOT_DIR=D:/UIT/NT219/libs/openssl/msvc
cmake --build build_windows_msvc --config Release --parallel
```

> [!TIP]
> Nếu bạn dùng Visual Studio 2022 thay vì 2026, thay `-G "Visual Studio 18 2026"` thành `-G "Visual Studio 17 2022"`. Nếu mở bằng PowerShell/CMD thông thường không tìm thấy `cl.exe`, CMake vẫn tự định vị Visual Studio qua `-G "Visual Studio ..."` miễn OpenSSL `-DOPENSSL_ROOT_DIR` trỏ đúng bản MSVC x64.

Chạy đầy đủ unit test, KAT và E2E CLI:

```bat
ctest --test-dir build_windows_msvc -C Release --output-on-failure
build_windows_msvc\Release\aes_tests.exe
build_windows_msvc\Release\aestool.exe --help
```

*(Lưu ý: chỉ chạy kiểm thử và kiểm tra `--help`; **không** chạy benchmark nếu bạn chỉ đang xác minh build và test).*

### Bước 3: Thiết lập Power Plan trên Windows trước khi đo chính thức

Khi sẵn sàng đo lại số liệu trên Windows thật:
1. Cắm sạc, đóng ứng dụng nặng (trình duyệt nhiều tab, Docker/VM, Windows Update).
2. Kiểm tra và chuyển Power Plan sang **High performance**:

```bat
powercfg /getactivescheme
powercfg /setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c
```

### Bước 4: Chạy Benchmark giao thức mới (v2)

```bat
scripts\bench.bat
```

Mặc định script xuất kết quả vào `Output\windows\bench_v2\`:
- `Output\windows\bench_v2\bench_windows_1MiB.csv` (`--runs 100 --ops 16 --warmup 1.5`)
- `Output\windows\bench_v2\bench_windows_100MiB.csv` (`--runs 100 --ops 1 --warmup 1.5`)
- `Output\windows\bench_v2\bench_windows_1GiB.csv` (`--runs 30 --ops 1 --warmup 1.5`)

Toàn bộ file baseline cũ trong `Output\windows\bench\` vẫn giữ nguyên.

### Bước 5: Vẽ biểu đồ và cập nhật báo cáo sau khi đo xong

Vẽ biểu đồ đơn OS Windows v2:

```bat
python scripts\plot_bench.py ^
  Output\windows\bench_v2\bench_windows_1MiB.csv ^
  Output\windows\bench_v2\bench_windows_100MiB.csv ^
  Output\windows\bench_v2\bench_windows_1GiB.csv ^
  --out-prefix Output\windows\bench_v2\plot_windows
```

Khi đã gom cả `Output\ubuntu\bench_v2\*.csv` và `Output\windows\bench_v2\*.csv` về cùng máy, tạo bộ so sánh `v2`:

```bat
python scripts\compare.py ^
  Output\ubuntu\bench_v2\bench_ubuntu_1MiB.csv ^
  Output\ubuntu\bench_v2\bench_ubuntu_100MiB.csv ^
  Output\ubuntu\bench_v2\bench_ubuntu_1GiB.csv ^
  Output\windows\bench_v2\bench_windows_1MiB.csv ^
  Output\windows\bench_v2\bench_windows_100MiB.csv ^
  Output\windows\bench_v2\bench_windows_1GiB.csv ^
  --out-dir Output\compare_v2
```

Sau khi có `Output\compare_v2\comparison.csv` và các ảnh PNG mới:
1. Mở [Output/compare_v2/comparison.csv](file:///d:/UIT/NT219/crypto-labs/lab2/Output/compare_v2/comparison.csv) để lấy số liệu mean, 95% CI, latency mới.
2. Cập nhật Bảng 1, Bảng 2 và Phụ lục P4 trong [docs/report.md](file:///d:/UIT/NT219/crypto-labs/lab2/docs/report.md) (nên ghi rõ bảng nào là **v2** và giữ tham chiếu tới `Output/compare/comparison.csv` như dữ liệu đối chứng **v1**).

---

## 4. Xử lý sự cố nhanh

| Lỗi / Triệu chứng | Nguyên nhân | Cách khắc phục |
|---|---|---|
| `Could NOT find OpenSSL` trên Windows | Chưa truyền `-DOPENSSL_ROOT_DIR` hoặc cache CMake trỏ sai đường dẫn | Xóa `CMakeCache.txt` (hoặc tạo thư mục build mới) và truyền `-DOPENSSL_ROOT_DIR=D:/UIT/NT219/libs/openssl/msvc` |
| Thiếu `libcrypto-3-x64.dll` hoặc `libcrypto-4-x64.dll` khi chạy `aestool.exe` | Thư mục `bin` của OpenSSL chưa nằm trong `PATH` | Copy DLL sang thư mục chứa `aestool.exe` (`build_windows_msvc\Release\`) hoặc thêm `D:\UIT\NT219\libs\openssl\<compiler>\bin` vào `PATH` |
| `scripts/bench.sh: bad interpreter` trên Linux | File bị chuyển sang CRLF khi sửa trên Windows | Chạy `sed -i 's/\r$//' scripts/bench.sh` |
| Thời gian benchmark `1GiB` khá lâu | `pure/sbox-table` chạy ~45–57 MB/s cho 30 runs enc + 30 runs dec (~35 phút) | Không ngắt giữa chừng; nếu chỉ muốn thử luồng trước, chạy `--sizes 1MiB,100MiB` hoặc `--dir enc` rồi mới chạy `1GiB` |
| Đồ thị `compare.py` báo thiếu file Linux/Windows | Tên file CSV không chứa chữ `ubuntu`/`linux` hoặc `windows` | Giữ nguyên quy ước đặt tên `bench_ubuntu_*.csv` và `bench_windows_*.csv` của script |
