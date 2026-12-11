# Báo Cáo Kỹ Thuật Tuần 5 (Lab 5): Chữ Ký Số Cổ Điển (`ECDSA RFC 6979` & `RSA-PSS-3072`)

- **Học phần:** NT219.R11.ANTT — Mật mã học và Ứng dụng (Khoa Mạng máy tính & Truyền thông, UIT – ĐHQG-HCM)
- **Sinh viên thực hiện:** Nguyễn Minh Thành — MSSV: `25521710`
- **Công cụ triển khai:** `sigtool` (CLI C++17), `sig_core` (thư viện tĩnh), `sigbench` (đo hiệu năng đa nền tảng)
- **Thư viện mật mã:** Crypto++ `8.9.0` (ECDSA + RFC 6979) và OpenSSL `4.0.2` EVP API (quản lý khóa PKCS#8/SPKI, RSA-PSS-3072, SHA-256/SHA-384)

---

## 1. Mục Tiêu và Kết Quả Đạt Được

Bài thực hành **Lab 5** tập trung vào thiết kế, hiện thực và kiểm chứng an toàn các lược đồ **chữ ký số rời (detached digital signatures)** cổ điển trên hai hệ đại số khác nhau: đường cong Elliptic (**ECDSA** trên NIST P-256 / P-384 với nonce tất định **RFC 6979**) và bài toán phân tích thừa số nguyên lớn (**RSA-PSS-3072** với SHA-256/SHA-384 và muối ngẫu nhiên `saltLen = hashLen`).

Toàn bộ yêu cầu cốt lõi lẫn mở rộng (+20 điểm cộng) đã được hoàn thiện và xác thực chéo giữa **Windows 10** (`MSVC 19.51` & `MinGW-w64 GCC 16.2.0`) và **Ubuntu 26.04.1 LTS** (`GCC 15.2.0`):

1. **ECDSA-P256 (bắt buộc) & ECDSA-P384 (+5 bonus):** Triển khai bằng `CryptoPP::ECDSA_RFC6979` bảo đảm nonce tất định HMAC-DRBG theo RFC 6979, xuất/nhập chữ ký ở cả định dạng thô IEEE P1363 (`r || s`, `64 B` / `96 B`) và ASN.1 DER (`ECDSA-Sig-Value`), kèm kiểm tra chính sách hàm băm (`ecdsa-p256` chỉ cho phép `sha256`; `ecdsa-p384` hỗ trợ `sha256` và `sha384`).
2. **RSA-PSS-3072:** Triển khai qua OpenSSL EVP với modulus cố định `3072 bit` (`384 B`), số mũ công khai $e = 65537$, MGF1 và muối ngẫu nhiên (`AutoSeeded`/CSPRNG `RAND_bytes`) có độ dài `saltLen = hashLen` (`32 B` cho SHA-256, `48 B` cho SHA-384).
3. **Quản lý khóa & Giao thức Fail-Closed:** Đọc/ghi PKCS#8 Private Key và SubjectPublicKeyInfo Public Key (PEM & DER), kiểm tra cấu trúc khóa (`EVP_PKEY_check` / `EVP_PKEY_public_check`), từ chối khóa yếu (`RSA < 3072 bit`), từ chối khóa mã hóa passphrase, kiểm soát mã thoát chuẩn `0..9`, hỗ trợ `batch-verify` đa luồng (`1..64` threads) và `--kat` runner chuẩn JSON.
4. **Phần mở rộng Bonus (+15):**
   - **Bonus A (Formula-level `formula-demo`):** Tự cài đặt từ `CryptoPP::Integer` phép cộng/nhân đôi/nhân điểm affine trên P-256, nghịch đảo Euclid mở rộng, `HMAC_DRBG` RFC 6979 kèm retry, bình phương-và-nhân RSA, và EMSA-PSS encode/verify (`RFC 8017 §9.1`) khớp từng bit với thư viện công nghiệp.
   - **Bonus B (`sigbench timing`):** Đo phân bố thời gian `verify()` (`2,000` lượt xáo trộn ngẫu nhiên cho 6 nhóm đầu vào hợp lệ/lỗi) trên cả Windows và Ubuntu kèm kiểm định phi tham số Mann-Whitney $U$.

---

## 2. Thiết Kế Kiến Trúc và Cơ Sở Toán Học

### 2.1 Kiến trúc mô-đun (`sig_core`, `sigtool`, `sigbench`)

| Thành phần | Tệp nguồn chính | Trách nhiệm kỹ thuật & Bảo vệ Fail-Closed |
|---|---|---|
| **Common & Digest** | `common.hpp/.cpp` | Định danh thuật toán/hàm băm, kiểm tra chính sách `check_hash_policy()`, bảng mã thoát `ExitCode (0..9)`, wrapper `EVP_Digest` |
| **Encoding & File I/O** | `encoding.hpp/.cpp` | Codec nghiêm ngặt Hex/Base64 (từ chối trailing bits không chuẩn tắc), kiểm tra UTF-8 chặt (`--text`), I/O nhị phân (`0600` trên POSIX) |
| **Key Lifecycle** | `keys.hpp/.cpp` | Sinh khóa `EVP_PKEY_Q_keygen`, tuần tự hóa PKCS#8/SPKI (PEM/DER), khóa chặt modulus RSA $= 3072$, kiểm tra điểm đường cong & `EVP_PKEY_check` |
| **Signers & DER Codec** | `signer.hpp/.cpp` | Backend `CryptoPP::ECDSA_RFC6979` & OpenSSL `RsaPss`, chuyển đổi P1363 $\leftrightarrow$ DER nghiêm ngặt (từ chối long-form / non-minimal integer) |
| **Formula Engine (Bonus)** | `formula.hpp/.cpp` | Số học đường cong P-256, RFC 6979 `HMAC_DRBG`, RSA modexp, EMSA-PSS encode/verify — *chỉ dùng cho mục đích giáo dục (variable-time)* |
| **KAT & CLI Dispatcher** | `kat.hpp/.cpp`, `cli.hpp/.cpp`, `main.cpp` | Runner vector JSON (`ecdsa-sign`, `verify`), `batch-verify` với một `Verifier` riêng mỗi worker thread, alias `--key`, UTF-8 Windows CLI |
| **Benchmark Engine** | `bench_main.cpp` | `sigbench-v2`: warm-up `1.5 s`, payload tổng hợp `xorshift64` seed `0x9e3779b97f4a7c15`, thu thập `N >= 30` block, đo RSS & metadata |

### 2.2 Cơ sở toán học: ECDSA + RFC 6979 vs. RSA-PSS-3072

#### A. ECDSA trên trường nguyên tố và hiểm họa Nonce Reuse
Trên nhóm cyclic cấp $n$ sinh bởi điểm cơ sở $G$ của đường cong NIST P-256 (`secp256r1`, độ an toàn $\sim 128\text{ bit}$) hoặc P-384 (`secp384r1`, $\sim 192\text{ bit}$), quá trình ký thông điệp $M$ với $z = \text{bits2int}(H(M))$ tạo cặp $(r, s)$:
$$R = kG = (x_R, y_R), \quad r = x_R \bmod n, \quad s = k^{-1}(z + r \cdot d) \bmod n$$
Nếu dùng bộ sinh ngẫu nhiên kém chất lượng khiến hai thông điệp $M_1 \ne M_2$ dùng chung một giá trị $k$ (cùng giá trị $r$), bất kỳ ai quan sát được $(r, s_1)$ và $(r, s_2)$ đều khôi phục tức thì $k$ và **khóa bí mật $d$**:
$$k \equiv (z_1 - z_2)(s_1 - s_2)^{-1} \pmod n, \qquad d \equiv r^{-1}(s_1 k - z_1) \pmod n$$
Thậm chí chỉ cần rò rỉ vài bit của $k$ qua nhiều chữ ký cũng đủ giải bài toán Hidden Number Problem bằng lưới LLL. **RFC 6979** loại bỏ hoàn toàn sự phụ thuộc vào entropy lúc ký bằng cách dẫn xuất $k$ tất định từ khóa bí mật $d$ và hàm băm thông điệp $h_1 = H(M)$ qua `HMAC_DRBG(K, V)` — đồng thời vẫn không thể phân biệt với $k$ ngẫu nhiên nếu không biết $d$.

#### B. RSA-PSS-3072 so với PKCS#1 v1.5
RSA-PSS (RFC 8017 §8.1 / §9.1) áp dụng lược đồ mã hóa xác suất **EMSA-PSS**: băm $M' = \texttt{0x00}^8 \parallel H(M) \parallel \text{salt}$ thành $H' = H(M')$, che khối dữ liệu `DB = PS || 0x01 || salt` bằng hàm tạo mặt nạ `MGF1(H', dbLen)`, rồi tính $s = m^d \bmod n$.
- **Vai trò của muối ngẫu nhiên (`salt = 32 B`):** Khiến hai lần ký trên cùng một thông điệp cho ra hai chữ ký hoàn toàn khác nhau, chặn phân tích tương quan và cung cấp chứng minh an toàn **EUF-CMA chặt** trong mô hình Random Oracle (giảm quy về bài toán RSA inversion), khắc phục điểm yếu cấu trúc đệm cố định dễ bị tấn công chọn tham số của PKCS#1 v1.5 (ví dụ Bleichenbacher `e=3` signature forgery khi kiểm tra padding không chặt).
- **Lựa chọn $e = 65537 = 2^{16}+1$:** Chỉ có trọng số Hamming bằng `2`, rút ngắn phép xác minh $s^e \bmod n$ xuống `17` phép nhân modulo (so với $\approx 4{,}608$ phép nhân khi ký $m^d \bmod n$ với $k=3072$), trong khi vẫn đủ lớn để tránh các cuộc tấn công số mũ nhỏ (Håstad's broadcast, Coppersmith short-pad).

---

## 3. Kiểm Chứng Đúng Đắn, KAT, Build Đa Trình Biên Dịch & Negative Testing

### 3.1 Kết quả Biên dịch & CTest đa nền tảng
- **Windows MSVC (`19.51.36260.0`, `/O2 /W4 /permissive- /EHsc /MT`):** Biên dịch `sig_core`, `sigtool.exe`, `sigbench.exe`, `sig_tests.exe` với `0` cảnh báo; `ctest` đạt **3/3 PASS** (`sig_tests` `17/17` test cases / `213` assertions, `sigtool_kat` `53/53`, `sigtool_cli_e2e`).
- **Windows MinGW-w64 GCC (`16.2.0`, `-O3 -Wall -Wextra -Wpedantic -Werror`):** Biên dịch `0` cảnh báo; `ctest` đạt **3/3 PASS** (`sig_tests`, `sigtool_kat`, `sigtool_cli_e2e`).
- **Windows Clang (`22.1.8`, `-O3 -Wall -Wextra -Wpedantic -Werror`):** Biên dịch & liên kết sạch `sig_core`, `sigtool.exe`, `sigbench.exe`; *lưu ý kỹ thuật:* giống Lab 1, `library/clang/libcryptopp.a` prebuilt trên Windows gặp xung đột ABI runtime `0xC0000374`, nên CMake tự động bỏ qua các test runtime trên Windows Clang và thực thi kiểm chứng/đo hiệu năng trên MSVC hoặc MinGW GCC.
- **Ubuntu 26.04.1 LTS (`GCC 15.2.0`, `-O3 -Wall -Wextra -Wpedantic`):** Thực thi đầy đủ `sigtool --kat kat/vectors.json` (**53/53 PASS, 0 failed**) và bộ benchmark `sigbench-v2`.

### 3.2 Độ bao phủ KAT (`53/53`) và Kiểm thử Tiêu cực (Fail-Closed)
- **KAT Runner (`Output/{windows,ubuntu}/kat/kat_results.txt`):** **53/53 PASS** trên cả Windows lẫn Ubuntu:
  - Ký tất định `ecdsa-sign` đối chiếu RFC 6979 Appendix A.2.5 / A.2.6 (P-256/SHA-256, P-384/SHA-256, P-384/SHA-384).
  - Xác thực SPKI DER `verify` hợp lệ (`ecdsa-p256`, `ecdsa-p384`, `rsa-pss-3072`) và các vector phủ định: đảo 1 bit trong `r`/chữ ký, sửa thông điệp, chữ ký cắt ngắn (`error:BAD_SIGNATURE`), chữ ký toàn `0x00` (`invalid`), sai hàm băm, sai thuật toán (`error:ALGO_MISMATCH`), vi phạm chính sách băm P-256 + SHA-384 (`error:HASH_POLICY`), khóa RSA-2048 yếu (`error:BAD_KEY`), RSA-PSS salt length `20 != 32` và chữ ký PKCS#1 v1.5 bị từ chối.
- **Tương tác chéo Crypto++ $\leftrightarrow$ OpenSSL (`[interop]`):** Chữ ký P1363 sinh bởi Crypto++ RFC 6979 chuyển sang DER được OpenSSL `EVP_DigestVerify` xác nhận hợp lệ, và ngược lại chữ ký DER sinh bởi OpenSSL `EVP_DigestSign` giải mã qua `ecdsa_der_to_p1363` được Crypto++ xác nhận hợp lệ cho cả P-256 và P-384.
- **Bonus Formula Self-Test (`sigtool formula-demo`):** Xác nhận sinh chữ ký P-256 RFC 6979 từ mạch số học tự viết **khớp chính xác từng bit (`fsig == lsig`)** với `CryptoPP::ECDSA_RFC6979`, và RSA-PSS tự viết (`modexp` + `EMSA-PSS`) tương tác hai chiều thành công với OpenSSL.
- **Kiểm tra Fail-Closed (`ExitCode 0..9`):** Khi xác minh thất bại, `sigtool verify` luôn trả về một thông điệp chung duy nhất (`FAIL: signature verification failed`, exit `1`) — không làm lộ lý do chi tiết (tránh signature/padding oracle); khóa PEM bị cắt xén/sai nhãn/mã hóa passphrase bị từ chối bằng exit `4` (`BAD_KEY`).

---

## 4. Phương Pháp và Kết Quả Thực Nghiệm Đa Nền Tảng

### 4.1 Cấu hình Phần cứng & Giao thức Đo

| Thông số | Windows 10 (MSVC) | Ubuntu 26.04.1 LTS (GCC) |
|---|---|---|
| **CPU & Tập lệnh** | Intel Core i7-8565U (4C/8T, AES-NI + AVX2, **không** có `sha_ni`) | Intel Core i7-8565U (4C/8T, AES-NI + AVX2, **không** có `sha_ni`) |
| **RAM & Lưu trữ** | `15.76 GiB` (~16 GB), SSD NVMe | `14.79 GiB` (~16 GB), SSD NVMe *(lsblk trả thêm các snap `loop`)* |
| **Hệ điều hành** | Windows 10 Home Single Language (Build 19045) | Ubuntu 26.04.1 LTS (Linux) |
| **Trình biên dịch & Cờ** | MSVC `19.51.36260.0` (`/O2 /Ob2 /DNDEBUG /W4 /MT`) | GNU GCC `15.2.0` (`-O3 -DNDEBUG -Wall -Wextra -Wpedantic`) |
| **Thư viện** | OpenSSL `4.0.2`, Crypto++ `8.9.0` | OpenSSL `4.0.2`, Crypto++ `8.9.0` |
| **Power Plan / Governor** | `High performance` | `powersave` *(ghi nhận trung thực từ `hardware.json`)* |
| **Giao thức `sigbench-v2`** | Warm-up `1.5 s` (`<= 1.0 s` cho RSA keygen), `N = 30` block độc lập, `block_ops = 1000` (`max_block_bytes = 64 MiB` $\Rightarrow$ `64 ops` @ 1 MiB, `8 ops` @ 8 MiB), seed `0x9e3779b97f4a7c15` | Đồng nhất 100% với Windows |

### 4.2 Độ trễ Keygen, Kích thước Khóa/Chữ ký và Mức dùng RAM (Peak RSS)

| Thuật toán | Keygen Windows (µs, Mean ± 95% CI) | Keygen Ubuntu (µs, Mean ± 95% CI) | Tỷ lệ Win/Ubu | Raw Sig | DER Sig | SPKI Pub (DER / PEM) | PKCS#8 Priv (DER) | Peak RSS (Win / Ubu) |
|---|---|---|---|---|---|---|---|---|
| **ECDSA-P256** | $47.68 \pm 0.44$ (`20,986 ops/s`) | $16.50 \pm 0.06$ (`60,596 ops/s`) | $2.89\times$ | `64 B` | `70–71 B` | `91 B` / `178 B` | `138 B` | `16.5 MiB` / `21.7 MiB` |
| **ECDSA-P384** | $1{,}109.73 \pm 4.10$ (`901.2 ops/s`) | $894.30 \pm 0.36$ (`1,118.2 ops/s`) | $1.24\times$ | `96 B` | `102–103 B` | `120 B` / `215 B` | `185 B` | `16.8 MiB` / `28.7 MiB` |
| **RSA-PSS-3072** | $275{,}377 \pm 67{,}213$ (`275.4 ms`, `5.67 ops/s`) | $183{,}524 \pm 50{,}272$ (`183.5 ms`, `8.47 ops/s`) | $1.50\times$ | `384 B` | N/A | `422 B` / `625 B` | `1,792–1,794 B` | `16.2 MiB` / `20.1 MiB` |

*(Ghi chú: Keygen RSA-3072 có SD rất lớn — `180.0 ms` trên Windows và `134.6 ms` trên Ubuntu — do bản chất xác suất của thuật toán tìm hai số nguyên tố mạnh 1536-bit ngẫu nhiên.)*

![Độ trễ sinh khóa Keygen trên Ubuntu với 95% Student-t CI](../Output/ubuntu/plots/keygen_latency.png)

### 4.3 Kết quả Ký & Xác Thực (SHA-256 Baseline & SHA-384) qua 4 Mốc Kích Thước

| Thuật toán / Hash | Thao tác | Payload | Windows Mean (µs) | Windows 95% CI | Win ops/s | Ubuntu Mean (µs) | Ubuntu 95% CI | Ubu ops/s | Tỷ lệ Win/Ubu |
|---|---|---|---|---|---|---|---|---|---|
| **SHA-256 (Hash only)** | `hash` | 1 KiB | `2.52` | `[2.51; 2.53]` | `396,514` | `2.16` | `[2.14; 2.17]` | `464,086` | `1.170×` |
| **SHA-256 (Hash only)** | `hash` | 16 KiB | `35.74` | `[34.29; 37.20]` | `28,252` | `29.29` | `[29.17; 29.40]` | `34,150` | `1.221×` |
| **SHA-256 (Hash only)** | `hash` | 1 MiB | `2,155.78` | `[2,110.10; 2,201.46]` | `465.2` | `1,879.23` | `[1,873.85; 1,884.60]` | `532.2` | `1.147×` |
| **SHA-256 (Hash only)** | `hash` | 8 MiB | `18,257.96` | `[16,962.15; 19,553.77]` | `55.9` | `15,345.16` | `[15,298.36; 15,391.96]` | `65.2` | `1.190×` |
| **SHA-384 (Hash only)** | `hash` | 8 MiB | `18,703.98` | `[17,555.72; 19,852.23]` | `54.8` | `10,921.30` | `[10,905.53; 10,937.08]` | `91.6` | `1.713×` |
| **ECDSA-P256 / SHA-256** | `sign` | 1 KiB | `1,003.42` | `[943.71; 1,063.13]` | `1,017.9` | `525.81` | `[524.12; 527.51]` | `1,902.0` | `1.908×` |
| **ECDSA-P256 / SHA-256** | `sign` | 16 KiB | `636.79` | `[622.77; 650.81]` | `1,575.1` | `618.45` | `[617.90; 619.01]` | `1,616.9` | `1.030×` |
| **ECDSA-P256 / SHA-256** | `sign` | 1 MiB | `4,899.75` | `[4,826.09; 4,973.41]` | `204.4` | `3,839.60` | `[3,837.15; 3,842.06]` | `260.4` | `1.276×` |
| **ECDSA-P256 / SHA-256** | `sign` | 8 MiB | `32,517.73` | `[32,332.69; 32,702.77]` | `30.8` | `26,386.75` | `[26,350.66; 26,422.83]` | `37.9` | `1.232×` |
| **ECDSA-P256 / SHA-256** | `verify` | 1 KiB | `2,563.98` | `[2,410.04; 2,717.92]` | `401.2` | `2,138.45` | `[2,129.44; 2,147.46]` | `467.7` | `1.199×` |
| **ECDSA-P256 / SHA-256** | `verify` | 16 KiB | `2,871.20` | `[2,809.65; 2,932.76]` | `349.3` | `2,176.38` | `[2,173.08; 2,179.68]` | `459.5` | `1.319×` |
| **ECDSA-P256 / SHA-256** | `verify` | 1 MiB | `6,718.54` | `[6,691.94; 6,745.13]` | `148.9` | `5,442.96` | `[5,440.69; 5,445.22]` | `183.7` | `1.234×` |
| **ECDSA-P256 / SHA-256** | `verify` | 8 MiB | `34,290.76` | `[34,150.52; 34,430.99]` | `29.2` | `27,958.47` | `[27,939.54; 27,977.40]` | `35.8` | `1.226×` |
| **ECDSA-P384 / SHA-384** | `sign` | 1 KiB | `1,814.19` | `[1,785.03; 1,843.35]` | `552.1` | `1,189.02` | `[1,185.68; 1,192.36]` | `841.1` | `1.526×` |
| **ECDSA-P384 / SHA-384** | `sign` | 8 MiB | `31,563.73` | `[31,381.69; 31,745.76]` | `31.7` | `21,260.05` | `[21,206.55; 21,313.55]` | `47.0` | `1.485×` |
| **ECDSA-P384 / SHA-384** | `verify` | 1 KiB | `5,857.35` | `[5,722.22; 5,992.47]` | `171.2` | `4,710.09` | `[4,661.80; 4,758.38]` | `212.5` | `1.244×` |
| **ECDSA-P384 / SHA-384** | `verify` | 8 MiB | `35,510.34` | `[35,346.75; 35,673.92]` | `28.2` | `24,599.31` | `[24,583.29; 24,615.33]` | `40.7` | `1.444×` |
| **RSA-PSS-3072 / SHA-256** | `sign` | 1 KiB | `2,251.30` | `[2,173.86; 2,328.75]` | `447.3` | `1,675.70` | `[1,674.95; 1,676.45]` | `596.8` | `1.343×` |
| **RSA-PSS-3072 / SHA-256** | `sign` | 16 KiB | `2,178.92` | `[2,164.18; 2,193.66]` | `459.1` | `1,706.44` | `[1,704.37; 1,708.51]` | `586.0` | `1.277×` |
| **RSA-PSS-3072 / SHA-256** | `sign` | 1 MiB | `4,861.86` | `[4,836.90; 4,886.82]` | `205.7` | `3,879.60` | `[3,874.33; 3,884.87]` | `257.8` | `1.253×` |
| **RSA-PSS-3072 / SHA-256** | `sign` | 8 MiB | `24,934.76` | `[24,228.26; 25,641.26]` | `40.3` | `18,927.54` | `[18,900.42; 18,954.66]` | `52.8` | `1.317×` |
| **RSA-PSS-3072 / SHA-256** | `verify` | 1 KiB | `57.67` | `[57.30; 58.05]` | `17,344.4` | `42.27` | `[42.21; 42.34]` | `23,656.2` | `1.364×` |
| **RSA-PSS-3072 / SHA-256** | `verify` | 16 KiB | `98.16` | `[97.64; 98.69]` | `10,189.3` | `76.37` | `[76.17; 76.58]` | `13,094.0` | `1.285×` |
| **RSA-PSS-3072 / SHA-256** | `verify` | 1 MiB | `2,827.15` | `[2,818.96; 2,835.35]` | `353.7` | `2,192.31` | `[2,189.85; 2,194.78]` | `456.1` | `1.290×` |
| **RSA-PSS-3072 / SHA-256** | `verify` | 8 MiB | `22,143.79` | `[22,013.81; 22,273.77]` | `45.2` | `17,227.67` | `[17,216.43; 17,238.90]` | `58.0` | `1.285×` |
| **RSA-PSS-3072 / SHA-384** | `verify` | 8 MiB | `14,767.07` | `[14,720.13; 14,814.00]` | `67.7` | `12,035.31` | `[11,997.62; 12,073.00]` | `83.1` | `1.227×` |

| ![Độ trễ Sign & Verify (Ubuntu)](../Output/ubuntu/plots/latency_vs_size.png) | ![Độ trễ Sign & Verify (Windows)](../Output/windows/plots/latency_vs_size.png) |
|---|---|
| ![Thông lượng ops/s (Ubuntu)](../Output/ubuntu/plots/throughput_ops_sec.png) | ![Tỷ lệ độ trễ Windows/Ubuntu](../Output/compare/cross_os_latency_ratio.png) |

---

## 5. Phân Tích Chuyên Sâu (So Sánh Toàn Diện)

### 5.1 Sự áp đảo của chi phí Băm trên dữ liệu lớn & SHA-384 vượt SHA-256
- Theo dữ liệu `summary.csv` (Ubuntu), ở `1 KiB`, phần băm SHA-256 (`2.16 µs`) chỉ chiếm `0.13%` thời gian ký RSA-PSS-3072 và `5.10%` thời gian xác thực RSA-PSS-3072 (`42.27 µs`). Khi tăng kích thước thông điệp lên `16 KiB` $\to$ `1 MiB` $\to$ `8 MiB`, tỷ trọng chi phí băm tăng vọt theo tuyến tính $O(N)$:
  - **RSA-PSS-3072 Verify:** `5.10%` (`1 KiB`) $\to$ `38.34%` (`16 KiB`) $\to$ `85.72%` (`1 MiB`) $\to$ **`89.07%` (`8 MiB`)** (Windows: `4.37%` $\to$ `36.41%` $\to$ `76.25%` $\to$ `82.45%`).
  - **RSA-PSS-3072 Sign:** `0.13%` (`1 KiB`) $\to$ `48.44%` (`1 MiB`) $\to$ **`81.07%` (`8 MiB`)**.
  - **ECDSA-P256 Sign (`8 MiB`):** So với baseline OpenSSL SHA-256 (`15.35 ms`), SHA-256 chiếm `58.15%` tổng thời gian (`26.39 ms`); phần chênh ~`10.5 ms` không phải toán học ECC (chỉ tốn `~0.52 ms` ở `1 KiB`), mà do `CryptoPP::ECDSA_RFC6979` dùng đường ống SHA-256 nội bộ của Crypto++ thay vì nhân assembly AVX2 của OpenSSL. Cộng cả hai lại, **băm thông điệp chiếm tới `~98%` tổng chi phí ký ECDSA tại 8 MiB**.
- **Nghịch lý SHA-384 nhanh hơn SHA-256:** Vì i7-8565U không có tập lệnh `sha_ni`, SHA-384 dùng thanh ghi 64-bit (`80` vòng, `128 B/block`) xử lý `8 MiB` trên Ubuntu chỉ mất **`10.92 ms`** (`732.5 MiB/s`), nhanh hơn SHA-256 32-bit (`15.35 ms`, `521.4 MiB/s`) tới **40.5%**. Do đó tại `8 MiB`, `ECDSA-P384 / SHA-384` ký nhanh hơn `ECDSA-P256 / SHA-256` (`21.26 ms` vs `26.39 ms`).

![Tỷ trọng chi phí Hash vs Sign/Verify (Ubuntu)](../Output/ubuntu/plots/hash_dominance.png)

### 5.2 Bất đối xứng Sign vs. Verify: ECDSA vs. RSA-PSS
- **RSA-PSS-3072:** Với thông điệp nhỏ `1 KiB`, **Verify nhanh gấp ~`39.6×`** (Ubuntu: `42.27 µs` vs. `1,675.70 µs`; Windows: `57.67 µs` vs. `2,251.30 µs`, tức **`39.0×`**). Nguyên nhân nằm ở $e = 65537$ (`17` phép nhân) so với CRT $d$ (`3072 bit`). Đặc tính này lý tưởng cho hệ thống *"ký ít, xác thực nhiều"* (TLS Handshake, xác thực gói cập nhật APT/firmware, PKI CA).
- **ECDSA-P256 / P-384:** Ngược lại hoàn toàn, tại `1 KiB` **Verify chậm gấp `4.07×` Sign trên Ubuntu** (`2,138.4 µs` vs. `525.8 µs`) và **`2.56×` trên Windows** (`2,564.0 µs` vs. `1,003.4 µs`) do phải tính tổ hợp hai điểm $u_1 G + u_2 Q$ (không thể dùng bảng tiền tính cố định cho $Q$) cộng thêm một phép nghịch đảo $s^{-1} \bmod n$. Khi lên tới `8 MiB`, sự chênh lệch bị san phẳng (`1.06×` P-256, `1.11×` P-384) vì chi phí băm thống trị cả hai chiều.

### 5.3 So sánh Đa nền tảng (Windows MSVC vs. Ubuntu GCC)
Từ `Output/compare/cross_os_summary.csv`, **Ubuntu GCC nhanh hơn Windows MSVC đồng đều ở toàn bộ các phép đo** với hệ số `Win/Ubu` phổ biến từ **`1.15×` đến `1.56×`** (ví dụ RSA-PSS-3072 Sign `1 KiB`: `1.34×`, Verify `1 KiB`: `1.36×`, ECDSA-P256 Keygen: `2.89×`, ECDSA-P384 SHA-384 Sign `8 MiB`: `1.48×`). Đáng chú ý hơn cả là **độ ổn định**: ngay cả khi Ubuntu chạy ở governor `powersave`, SD chỉ quanh `0.17–15 µs` trên các tác vụ nhỏ, trong khi Windows (`High performance`) xuất hiện các đột biến nhiễu nền ở `ecdsa-p256 sign 1 KiB` (`1,003 ± 160 µs` lớn hơn cả `16 KiB` `637 ± 38 µs`) và `ecdsa-p384 verify 1 KiB` (`11,757 ± 3,515 µs` gấp `2.54×` Ubuntu).

### 5.4 Đối chiếu với Chữ ký Hậu Lượng Tử Lab 6 (`ML-DSA`, FIPS 204)

| Lược đồ | Nhóm toán học | Mức an toàn | Public Key | Private Key (PK8/SK) | Chữ ký (Signature) | Hệ số phình Sig so với ECDSA-P256 |
|---|---|---|---|---|---|---|
| **ECDSA-P256** (đo từ `sizes.csv`) | ECDLP (`secp256r1`) | Cổ điển ~128-bit | `91 B` (SPKI DER) | `138 B` (DER) | `64 B` (raw) / `70–71 B` (DER) | $1.0\times$ |
| **ECDSA-P384** (đo từ `sizes.csv`) | ECDLP (`secp384r1`) | Cổ điển ~192-bit | `120 B` (SPKI DER) | `185 B` (DER) | `96 B` (raw) / `102–103 B` (DER) | $1.5\times$ |
| **RSA-PSS-3072** (đo từ `sizes.csv`) | IFP (`n = 3072 b`) | Cổ điển ~128-bit | `422 B` (SPKI DER) | `1,792–1,794 B` (DER) | `384 B` | $6.0\times$ |
| **ML-DSA-44** (FIPS 204 Table 2) | Module-Lattice (MLWE) | NIST Level 2 (PQC) | `1,312 B` | `2,560 B` | `2,420 B` | **$37.8\times$** (vs. RSA-PSS: $6.3\times$) |
| **ML-DSA-65** (FIPS 204 Table 2) | Module-Lattice (MLWE) | NIST Level 3 (PQC) | `1,952 B` | `4,032 B` | `3,309 B` | **$51.7\times$** |
| **ML-DSA-87** (FIPS 204 Table 2) | Module-Lattice (MLWE) | NIST Level 5 (PQC) | `2,592 B` | `4,896 B` | `4,627 B` | **$72.3\times$** |

Chuyển dịch sang PQC ở Lab 6 giúp kháng thuật toán Shor trên máy tính lượng tử nhưng đẩy kích thước khóa công khai và chữ ký tăng theo cấp số nhân (gần 38–72 lần so với ECDSA), đòi hỏi phân mảnh MTU lớn hơn trong bắt tay TLS 1.3 và chuỗi chứng chỉ X.509 hybrid.

---

## 6. Bảo Mật Kỹ Thuật & Thực Nghiệm Timing Variance (Bonus B)

### 6.1 Kết quả đo Timing Variance (`N = 2,000` lượt xáo trộn / phân loại)

| Hệ thống / Thuật toán | Nhóm kiểm thử `verify()` | Ubuntu Med (µs) | Ubuntu Δ (%) | Ubuntu $p$ (MW-$U$) | Windows Med (µs) | Windows Δ (%) | Windows $p$ (MW-$U$) |
|---|---|---|---|---|---|---|---|
| **ECDSA-P256** | `valid` *(chuẩn)* | `2,124.50` | `0.00%` | `1.0` | `2,742.90` | `0.00%` | `1.0` |
| ECDSA-P256 | `message_modified` | `2,090.61` | `-1.60%` | `5.8e-168` | `2,730.40` | `-0.46%` | `2.1e-45` |
| ECDSA-P256 | `sig_bitflip_first_byte` | `2,122.82` | `-0.08%` | `1.4e-7` | `2,719.50` | `-0.85%` | `2.9e-72` |
| ECDSA-P256 | `sig_bitflip_last_byte` | `2,143.38` | `+0.89%` | `1.0e-81` | `2,711.60` | `-1.14%` | `7.6e-90` |
| ECDSA-P256 | `wrong_public_key` | `2,128.69` | `+0.20%` | `0.09` | `2,733.05` | `-0.36%` | `8.9e-36` |
| ECDSA-P256 | **`signature_all_zero`** | **`8.55`** | **`-99.60%`** | `0.0` | **`14.50`** | **`-99.47%`** | `0.0` |
| **RSA-PSS-3072** | `valid` *(chuẩn)* | `42.46` | `0.00%` | `1.0` | `59.80` | `0.00%` | `1.0` |
| RSA-PSS-3072 | `message_modified` | `42.73` | `+0.64%` | `1.1e-78` | `60.60` | `+1.34%` | `8.2e-124` |
| RSA-PSS-3072 | `sig_bitflip_first_byte` | `39.74` | `-6.39%` | `0.0` | `56.30` | `-5.85%` | `0.0` |
| RSA-PSS-3072 | `sig_bitflip_last_byte` | `39.74` | `-6.40%` | `0.0` | `56.30` | `-5.85%` | `0.0` |
| RSA-PSS-3072 | `signature_all_zero` | `39.74` | `-6.39%` | `0.0` | `56.30` | `-5.85%` | `0.0` |
| RSA-PSS-3072 | `wrong_public_key` | `6.59` (Ubu) / `56.30` (Win) | `-84.48%` / `-5.85%` | `0.0` | `56.30` | `-5.85%` | `0.0` |

| ![Phân bố Timing Verify (Ubuntu)](../Output/ubuntu/plots/timing_variance.png) | ![Phân bố Timing Verify (Windows)](../Output/windows/plots/timing_variance.png) |
|---|---|

### 6.2 Giải thích bảo mật & Bề mặt tấn công
1. **Vì sao `verify()` thoát sớm trên chữ ký không hợp lệ không rò rỉ khóa?** Hàm `verify()` chỉ xử lý các đầu vào công khai (`pub`, `msg`, `sig`). Khi chữ ký là toàn bit `0` (`r = 0`), kiểm tra miền $1 \le r < n$ thoát sớm tức thì (`-99.5%`); với RSA-PSS, khi `em.back() != 0xBC`, giải mã PSS dừng sớm trước khi gọi `MGF1` và `SHA-256` (`-6%`), hoặc ở một số khóa ngẫu nhiên có $s \ge n$ sẽ rẽ nhánh sớm hơn (`-84.5%` trên mẫu Ubuntu). Điều này hoàn toàn vô hại cho bí mật khóa vì không tồn tại khóa bí mật trong ngữ cảnh `verify()`. Ngược lại, **quá trình `sign()`** (sử dụng $d$ hoặc $k$) bắt buộc phải **constant-time**: nếu dùng `formula-demo` (lũy thừa *square-and-multiply* phân nhánh theo từng bit của $d$ và `pt_mul` không hằng thời gian) trong sản xuất, kẻ tấn công dùng Flush+Reload hay đo điện năng (SPA/DPA) có thể khôi phục từng bit khóa bí mật. Crypto++ và OpenSSL 4.0 phòng thủ bằng thuật toán ladder/window constant-time cùng RSA blinding.
2. **Rủi ro Fault Injection & Deterministic ECDSA:** Trong lỗi phần cứng (*BellCoRe fault attack* trên RSA-CRT, hoặc Rowhammer/glitch làm biến đổi một bước của ECDSA RFC 6979), nếu kẻ tấn công ép ký cùng thông điệp hai lần với trạng thái sai lệch dẫn tới thay đổi $k$ hoặc một nhánh CRT, bí mật có thể bị lộ. Do đó hệ thống production cần xác thực lại chữ ký ngay sau khi ký (*verify-after-sign*) và bảo vệ khóa riêng trên ổ đĩa (khuyến nghị bổ sung mã hóa PKCS#8 mật khẩu khi triển khai thực tế).
3. **Ngăn chặn Error Oracle:** Dù xác thực thất bại do sai khóa, sai padding PSS, sai kích thước (sau bước check DER) hay sai nội dung, `sigtool verify` chỉ trả về đúng một thông điệp chung nhất quán và exit code `1`.

---

## 7. Kết Luận & Bảng Tự Chấm Điểm (Rubric)

Lab 5 đã hoàn thiện đầy đủ và vượt chuẩn bài thực hành Chữ ký số cổ điển: kiểm chứng **53/53 vector KAT**, **17/17 Catch2 unit tests**, tương tác chéo Crypto++/OpenSSL, **biên dịch sạch trên Windows (MSVC, MinGW GCC, Clang)** lẫn Ubuntu GCC, hoàn tất bộ benchmark `N = 30` có 95% Student-t CI trên cả 2 OS cùng toàn bộ phần mở rộng **ECDSA-P384 (+5)**, **Formula-level (+10)** và **Timing Variance (+5)**.

| Tiêu chí Rubric | Điểm tối đa | Tự đánh giá | Minh chứng |
|---|---|---|---|
| Correct ECDSA sign/verify (RFC 6979) | 20 (+5 P-384) | 25 | `src/signer.cpp`, `kat/vectors.json` (RFC 6979 A.2.5/A.2.6) |
| Correct RSA-PSS-3072 sign/verify | 20 | 20 | `src/signer.cpp`, `kat/vectors.json`, `sig_tests` |
| Robust key handling & formats (PEM/DER, raw/DER/hex/b64) | 15 | 15 | `src/keys.cpp`, `src/encoding.cpp`, `sig_tests [keys],[encoding]` |
| Negative tests, batch-verify & UX | 10 | 10 | `ExitCode 0..9`, `batch-verify`, `tests/cli_e2e.cmake` |
| Performance study & deep analysis (Win vs. Ubuntu) | 20 | 20 | `Output/{windows,ubuntu,compare}/`, `plot_bench.py`, `sigbench-v2` |
| Cross-platform build & documentation | 5 | 5 | `guide.md`, `README.md`, MSVC + GCC + Clang (Win) & Ubuntu |
| Report quality | 10 | 10 | `lab5/docs/report.md` & `docs/report.tex` (Chương 5) |
| **Bonus:** Formula-level + Timing variance + P-384 | +15 | +15 | `src/formula.cpp`, `sigtool formula-demo`, `sigbench timing` |
| **Tổng cộng** | **100 (+15)** | **115** | Đạt 100% yêu cầu cốt lõi và mở rộng |

---

## Phụ Lục: Cam Kết Liêm Chính Học Thuật & Đạo Đức
- Toàn bộ mã nguồn C++17 (`sig_core`, `sigtool`, `sigbench`, `formula`), bộ kiểm thử KAT/Catch2, số liệu benchmark thô trong `Output/` và phân tích đều được thực hiện trung thực, dựa trên thư viện chuẩn Crypto++ 8.9.0 và OpenSSL 4.0.2 có trích dẫn đầy đủ.
- Các khóa trong repo và `kat/vectors.json` hoàn toàn là khóa thử nghiệm công khai (không có bí mật sản xuất); phân tích *Timing Variance* thực hiện ngoại tuyến trên dữ liệu tổng hợp không nhắm vào bất kỳ hệ thống bên thứ ba nào.
