# Báo cáo Thực hành Lab 6: Mật mã Hậu lượng tử — Chữ ký số ML-DSA, Cơ chế Đóng gói Khóa ML-KEM và Chứng chỉ PQ

## 1. Mục tiêu và Đối chiếu Yêu cầu Đầu bài

Lab 6 triển khai, kiểm chứng và đánh giá hiệu năng hệ thống mật mã hậu lượng tử (Post-Quantum Cryptography — PQC) dựa trên bộ tiêu chuẩn NIST tháng 8/2024 (**FIPS 203 ML-KEM** và **FIPS 204 ML-DSA**) bằng C++17 trên nền tảng **OpenSSL 4.0.2 EVP API**, kết hợp công cụ dòng lệnh `pqtool` và động cơ đo hiệu năng `pqbench`.

### Đối chiếu mức độ hoàn thành so với yêu cầu Lab 6
- **ML-DSA (FIPS 204):** Hỗ trợ đầy đủ `ML-DSA-44` (bắt buộc, NIST Level 2), `ML-DSA-65` (tùy chọn mở rộng, NIST Level 3), và `ML-DSA-87` (NIST Level 5); hỗ trợ chế độ ký hedged mặc định lẫn deterministic, chuỗi ngữ cảnh phân tách miền (`0..255` byte), và `batch-verify` đa luồng (`1..64` luồng).
- **ML-KEM (FIPS 203):** Hỗ trợ đầy đủ `ML-KEM-512` (bắt buộc, NIST Level 1), `ML-KEM-768` (Level 3), và `ML-KEM-1024` (Level 5); thực hiện đóng gói (`encaps`) và mở gói (`decaps`) theo biến đổi Fujisaki–Okamoto với cơ chế từ chối ngầm (implicit rejection), kèm `batch-encaps` và `batch-decaps` đa luồng.
- **Chứng chỉ Post-Quantum tối giản (PQ Certificate Mini-Project):** Hỗ trợ `cert-issue`, `cert-verify`, `cert-show` dưới định dạng JSON (dùng bộ phân tích/tuần tự hóa nội bộ tự cài đặt, không dùng thư viện JSON bên ngoài); bảo vệ dữ liệu cần ký chính tắc (canonical TBS) với context string `"pq-cert-v1"`, từ chối trường lạ (fail-closed) và từ chối dùng khóa ML-KEM làm khóa CA ký chứng chỉ.
- **Định dạng & Kiểm thử:** Nạp/xuất khóa PKCS#8 và SPKI theo PEM/DER (tự động nhận diện khi nạp); chữ ký `raw`/`hex`/`base64`; bản mã KEM nhị phân/`hex`/`base64`; bộ KAT JSON (`51/51` đạt); kiểm thử đơn vị Catch2 (`19/19` test cases, `17,486` assertions); Negative Testing đầy đủ (`ExitCode 0..10`).
- **Phần mở rộng (Bonus A & B):**
  - **Bonus A (`formula-demo`):** Tự cài đặt ML-KEM từ nguyên thủy toán học — NTT/INTT trên vành $\mathbb{Z}_{3329}[X]/(X^{256}+1)$ với $\zeta = 17$, lấy mẫu từ chối `SampleNTT`, phân phối nhị thức `SamplePolyCBD`, nén/giải nén `Compress`/`Decompress`, K-PKE và biến đổi FO có lựa chọn hằng thời gian (constant-time mask) — kiểm chứng khớp từng bit với OpenSSL 4.0.2 cho cả `ML-KEM-512/768/1024`.
  - **Bonus B (`timing` & `signdist`):** Đo phương sai thời gian xáo trộn ngẫu nhiên ($N = 2{,}000$/nhóm) trên xác thực `ML-DSA-44` và giải gói `ML-KEM-512`, cùng thực nghiệm phân bố độ trễ lấy mẫu từ chối khi ký `ML-DSA-44` (`hedged` vs. `deterministic`).
- **Ghi nhận minh bạch về dữ liệu thực nghiệm:** Phép đo `batch-decaps` đa luồng được kiểm chứng tự động trong bộ kiểm thử Catch2 (`25` bản mã, `4` luồng, kiểm tra khớp bí mật và phát hiện giả mạo), còn số liệu thông lượng thống kê $N=30$ được thu thập bởi `pqbench`; ngoài ra, bộ nhận diện ổ đĩa trên Ubuntu ghi nhận các thiết bị loop của Snap trước ổ NVMe vật lý trên cùng máy trạm dual-boot.

---

## 2. Cơ sở Toán học, Kiến trúc và Phân tích Bảo mật

### 2.1 Kiến trúc phân hệ và Nguyên tắc Fail-Closed
Hệ thống được tổ chức thành thư viện lõi `pq_core` cùng hai tệp thực thi `pqtool` và `pqbench`:
- **Phân hệ Tham số & Chính sách (`Common`):** Ánh xạ định danh thuật toán chuẩn FIPS 203/204, bảng kích thước khóa/chữ ký/bản mã, kiểm tra hỗ trợ OpenSSL $\ge 3.5$, và so sánh hằng thời gian bằng `CRYPTO_memcmp`.
- **Phân hệ Mã hóa I/O & JSON nội bộ (`Encoding`, `Json`):** Giải mã Hex/Base64 nghiêm ngặt (từ chối đệm không chuẩn), kiểm tra hợp lệ chuỗi UTF-8 (bác bỏ surrogate đơn lẻ và chuỗi overlong), ghi khóa bí mật với quyền `0600` trên POSIX, cùng bộ phân tích JSON RFC 8259 tự cài đặt từ đầu (giới hạn độ sâu $128$, từ chối khóa trùng lặp).
- **Phân hệ Quản trị Khóa (`Keys`):** Sinh khóa từ CSPRNG hệ điều hành (`EVP_PKEY_Q_keygen`), kiểm tra nghiêm ngặt loại khóa (`ALGO_MISMATCH`) và kích thước thực tế khi nạp PKCS#8/SPKI, từ chối khóa bí mật có mật khẩu bảo vệ tương tác.
- **Phân hệ Chữ ký ML-DSA & Đóng gói ML-KEM (`Dsa`, `Kem`):** Bọc `EVP_DigestSign`/`EVP_DigestVerify` (hỗ trợ `deterministic` và `context-string`) và `EVP_PKEY_encapsulate`/`EVP_PKEY_decapsulate`.
- **Phân hệ Chứng chỉ PQ (`Cert`):** Sắp xếp khóa JSON theo thứ tự từ điển cho phần dữ liệu ký, ký với context `"pq-cert-v1"` để tách miền, kiểm tra chữ ký trước khi kiểm tra chính sách thời hạn/issuer (ưu tiên báo `VerifyFailed` khi giả mạo nội dung), và bác bỏ mọi trường bổ sung không được ký.

### 2.2 ML-DSA (FIPS 204): Kích thước, Rejection Sampling và So sánh với ECDSA
ML-DSA dựa trên bài toán **Module-LWE** và **Module-SIS** trên vành đa thức $\mathbb{Z}_q[X]/(X^{256}+1)$ với $q = 8380417$. Khác với ECDSA cổ điển (dễ bị thu hồi khóa bí mật ngay lập tức nếu tái sử dụng hoặc lộ một phần nonce $k$, buộc phải áp dụng **RFC 6979**), ML-DSA sử dụng cơ chế **Fiat–Shamir with Aborts (Rejection Sampling)**: khi tạo chữ ký, vector mặt nạ $y$ được lấy mẫu ngẫu nhiên (hedged với $32$ byte ngẫu nhiên từ CSPRNG mặc định, hoặc tất định $0^{32}$ khi bật chế độ deterministic), và ứng viên chữ ký $z = y + c s_1$ chỉ được phát hành nếu $\|z\|_\infty < \gamma_1 - \beta$ và chuẩn kiểm tra hint thỏa điều kiện an toàn để không làm lộ thông tin thống kê về khóa bí mật $(s_1, s_2)$. Do mỗi thông điệp sử dụng khóa bí mật hàm băm $K$ kết hợp mật mã đối xứng/CSPRNG và lặp từ chối cho tới khi thỏa biên hình học, ML-DSA **không mắc lỗi sụp đổ khóa kiểu nonce reuse của ECDSA**. Đổi lại, kích thước chữ ký ML-DSA (`2,420 B` đến `4,627 B`) lớn hơn từ **$37.8\times$ đến $72.3\times$** so với ECDSA-P256 (`64 B`).

### 2.3 ML-KEM (FIPS 203): Biến đổi Fujisaki–Okamoto và An toàn IND-CCA2
ML-KEM làm việc trên vành $\mathbb{Z}_{3329}[X]/(X^{256}+1)$ ($\zeta = 17$ là căn nguyên thủy bậc $256$ của $1 \bmod 3329$), tăng tốc phép nhân đa thức từ $O(N^2)$ xuống $O(N \log N)$ nhờ **Number Theoretic Transform (NTT)**. Để nâng cấp lược đồ K-PKE an toàn IND-CPA thành KEM an toàn **IND-CCA2** chống tấn công bản mã lựa chọn, ML-KEM áp dụng biến đổi **Fujisaki–Okamoto (FO)** với **từ chối ngầm (Implicit Rejection)**:
1. Bên giải gói giải mã tạm $m' = \text{K-PKE.Decrypt}(dk_{\text{PKE}}, c)$ và tái mã hóa $(K', r') = G(m' \parallel H(ek))$, $c' = \text{K-PKE.Encrypt}(ek, m', r')$.
2. So sánh $c \stackrel{?}{=} c'$ bằng mặt nạ hằng thời gian: nếu khớp, trả về khóa phiên thật $K'$; nếu khác (bản mã bị sửa đổi), trả về khóa giả ngẫu nhiên tất định $\bar{K} = J(z \parallel c)$ thay vì ném ngoại lệ hay báo lỗi giải mã. Nhờ vậy kẻ tấn công không thu được oracle phân biệt hợp lệ/không hợp lệ qua lỗi hay độ trễ, trong khi tầng giao thức kế tiếp (ví dụ AEAD/TLS Key Schedule) phát hiện giả mạo khi khóa phiên không khớp.
3. So với trao đổi khóa RSA-3072 (`CT = 384 B`), bản mã ML-KEM-512 (`768 B`) và ML-KEM-768 (`1,088 B`) lớn hơn **$2.0\times$–$2.83\times$**, nhưng tốc độ thực thi nhanh hơn hàng chục đến hàng trăm lần.

### 2.4 Chứng chỉ Hậu lượng tử và Lộ trình Chuyển dịch PQ-TLS
- **Vì sao ML-KEM không dùng để ký:** ML-KEM chỉ cung cấp cơ chế đóng/mở khóa phiên đối xứng (key establishment) cho bên sở hữu khóa công khai, hoàn toàn không có thuật toán ký/xác thực chữ ký số; vì vậy khóa công khai ML-KEM có thể là đối tượng được cấp chứng chỉ (`subject`), nhưng khóa CA ký chứng chỉ bắt buộc phải là thuật toán chữ ký (`ML-DSA`).
- **Chứng chỉ lai (Hybrid Certificates) & Lộ trình PQ-TLS 1.3:** Trong giai đoạn chuyển tiếp, các hệ thống thực tế kết hợp chứng chỉ/trao đổi khóa cổ điển với hậu lượng tử (ví dụ `X25519MLKEM768` cho trao đổi khóa và chữ ký kép `ECDSA + ML-DSA` hoặc tách lớp Root/Intermediate CA sang ML-DSA) nhằm bảo toàn tương thích ngược đồng thời kháng cả tấn công "Thu thập trước, giải mã sau" (Harvest Now, Decrypt Later) lẫn năng lực giải mã của máy tính lượng tử.

---

## 3. Kết quả Kiểm chứng Đúng đắn (KAT, Catch2 & Đa Trình biên dịch)

- **Biên dịch & CTest đa trình biên dịch:**
  - **Windows 10:** Cả ba trình biên dịch **MSVC 19.51.36260.0** (`/W4 /MT`), **MinGW-w64 GCC 16.2.0** (`-Wall -Wextra -Wpedantic -Werror`), và **Windows Clang 22.1.8** (`-Wall -Wextra -Wpedantic -Werror`) đều biên dịch sạch và vượt qua **3/3 bài kiểm thử CTest** (`pq_tests`, `pqtool_kat`, `pqtool_formula_demo`). Khác với Lab 1 và Lab 5 (vốn bị xung đột ABI do liên kết Crypto++), Lab 6 chỉ liên kết trực tiếp OpenSSL 4.0.2 nên **Windows Clang chạy thông suốt toàn bộ kiểm thử runtime**.
  - **Ubuntu 26.04.1 LTS (GCC 15.2.0):** Biên dịch Release (`-O3`), vượt qua toàn bộ KAT và hoàn tất trọn vẹn bộ benchmark.
- **Known Answer Tests (`51/51 PASS` trên cả Windows và Ubuntu):** Kiểm chứng đầy đủ cả 6 bộ tham số (`ML-KEM-512/768/1024`, `ML-DSA-44/65/87`), bao gồm sinh khóa tất định từ seed, đóng/mở gói, từ chối ngầm khi sửa bit phần $u$/$v$ hoặc sai khóa riêng, ký tất định có và không có context, cùng các ca phủ định xác thực chữ ký (sai thông điệp, sai context, lật bit chữ ký, sửa khóa công khai, cắt ngắn chữ ký, sai độ dài khóa).
- **Unit Tests Catch2 (`19/19 Test Cases`, `17,486 Assertions PASS`):** Kiểm tra round-trip PEM/DER, từ chối khóa rỗng/hỏng/tráo loại (`BadKey`, `AlgoMismatch`), tính tất định vs. hedged của ML-DSA, từ chối ngầm và sai kích thước của ML-KEM, chuẩn hóa Hex/Base64/UTF-8, chứng chỉ PQ (phát hiện sửa từng trường, hết hạn, sai issuer, chèn trường lạ, tách miền context `"pq-cert-v1"`), kiểm thử dòng lệnh đầu cuối (`batch-verify`, `batch-decaps`), và đối chiếu **Bonus A** (`formula-demo`) khớp từng bit với OpenSSL 4.0.2.

---

## 4. Đánh giá Hiệu năng Thực nghiệm Đa nền tảng (`sigbench-v2`)

### 4.1 Môi trường phần cứng và Giao thức đo
| Thông số | Windows 10 Home (Build 19045) | Ubuntu 26.04.1 LTS |
|---|---|---|
| **CPU / RAM** | Intel Core i7-8565U (4 nhân / 8 luồng; `aes`, `avx2`, không `sha_ni`) / `15.76 GiB` | Intel Core i7-8565U (4 nhân / 8 luồng; `aes`, `avx2`, không `sha_ni`) / `14.79 GiB` |
| **Lưu trữ / Power** | SSD NVMe / Power Plan: `High performance` | SSD NVMe (`nvme0n1`; bộ đo ghi nhận trước `loop0..2`) / Governor: `performance` |
| **Trình biên dịch & Cờ** | MSVC `19.51.36260.0` (`/O2 /Ob2 /DNDEBUG /W4 /MT`) | GNU GCC `15.2.0` (`-O3 -DNDEBUG -Wall -Wextra -Wpedantic`) |
| **Thư viện mật mã** | OpenSSL `4.0.2` (25 Aug 2026) | OpenSSL `4.0.2` (25 Aug 2026) |
| **Giao thức `sigbench-v2`** | Warm-up `1.5 s`, $N=30$ blocks, `block_ops = 1000` (trần `64 MiB/block`: `64` @ 1 MiB, `8` @ 8 MiB), seed `0x9e3779b97f4a7c15` | Warm-up `1.5 s`, $N=30$ blocks, `block_ops = 1000` (trần `64 MiB/block`: `64` @ 1 MiB, `8` @ 8 MiB), seed `0x9e3779b97f4a7c15` |

### 4.2 Kích thước Khóa, Chữ ký/Bản mã và Peak RSS
| Thuật toán | NIST Level | Raw PK (SPKI DER / PEM) | Raw SK (PKCS#8 DER) | Sig / Ciphertext | Shared Secret | Peak RSS (Win / Ubuntu) |
|---|---:|---:|---:|---:|---:|---:|
| `ML-DSA-44` | 2 (~128b) | `1,312 B` (`1,334` / `1,860 B`) | `2,560 B` (`2,626 B`) | `2,420 B` | — | `16.20` / `16.79 MiB` |
| `ML-DSA-65` | 3 (~192b) | `1,952 B` (`1,974` / `2,726 B`) | `4,032 B` (`4,098 B`) | `3,309 B` | — | `16.16` / `16.94 MiB` |
| `ML-DSA-87` | 5 (~256b) | `2,592 B` (`2,614` / `3,595 B`) | `4,896 B` (`4,962 B`) | `4,627 B` | — | `16.31` / `17.01 MiB` |
| `ML-KEM-512` | 1 (~AES-128) | `800 B` (`822` / `1,166 B`) | `1,632 B` (`1,730 B`) | `768 B` | `32 B` | `7.82` / `8.64 MiB` |
| `ML-KEM-768` | 3 (~AES-192) | `1,184 B` (`1,206` / `1,686 B`) | `2,400 B` (`2,498 B`) | `1,088 B` | `32 B` | `7.85` / `8.65 MiB` |
| `ML-KEM-1024` | 5 (~AES-256) | `1,568 B` (`1,590` / `2,206 B`) | `3,168 B` (`3,266 B`) | `1,568 B` | `32 B` | `7.90` / `8.63 MiB` |

### 4.3 Hiệu năng ML-KEM (FIPS 203): Keygen, Encaps và Decaps
| Thuật toán | Thao tác | Ubuntu ($\mu\text{s}$, Mean $\pm$ 95% CI) | Ubuntu (`ops/s`) | Windows ($\mu\text{s}$, Mean $\pm$ 95% CI) | Windows (`ops/s`) | Tỷ số Win/Ubu |
|---|---|---:|---:|---:|---:|---:|
| `ML-KEM-512` | `keygen` | $28.79 \pm 0.06$ | $34{,}734$ | $74.61 \pm 2.97$ | $13{,}530$ | $2.59\times \pm 0.10$ |
| `ML-KEM-512` | `encaps` | $18.66 \pm 0.003$ | $53{,}580$ | $56.01 \pm 6.28$ | $18{,}585$ | $3.00\times \pm 0.34$ |
| `ML-KEM-512` | `decaps` | $28.53 \pm 0.12$ | $35{,}061$ | $83.27 \pm 3.93$ | $12{,}195$ | $2.92\times \pm 0.14$ |
| `ML-KEM-768` | `keygen` | $46.19 \pm 0.15$ | $21{,}650$ | $106.29 \pm 3.81$ | $9{,}488$ | $2.30\times \pm 0.08$ |
| `ML-KEM-768` | `encaps` | $25.69 \pm 0.04$ | $38{,}921$ | $79.40 \pm 6.09$ | $12{,}988$ | $3.09\times \pm 0.24$ |
| `ML-KEM-768` | `decaps` | $39.19 \pm 0.07$ | $25{,}514$ | $126.60 \pm 14.14$ | $8{,}336$ | $3.23\times \pm 0.36$ |
| `ML-KEM-1024` | `keygen` | $70.28 \pm 0.09$ | $14{,}229$ | $164.42 \pm 12.87$ | $6{,}289$ | $2.34\times \pm 0.18$ |
| `ML-KEM-1024` | `encaps` | $33.99 \pm 0.06$ | $29{,}419$ | $87.83 \pm 1.78$ | $11{,}419$ | $2.58\times \pm 0.05$ |
| `ML-KEM-1024` | `decaps` | $51.44 \pm 0.07$ | $19{,}439$ | $130.79 \pm 2.77$ | $7{,}668$ | $2.54\times \pm 0.05$ |

![ML-KEM Ubuntu](../Output/ubuntu/plots/ubuntu_mlkem_latency.png)
![ML-KEM Windows](../Output/windows/plots/windows_mlkem_latency.png)

### 4.4 Hiệu năng ML-DSA (FIPS 204) và Hàm băm cơ sở qua 4 mốc Payload
| Thuật toán / Hash | Thao tác | Payload | Ubuntu ($\mu\text{s}$, 95% CI) | Windows ($\mu\text{s}$, 95% CI) | Ubu / Win (`ops/s`) | Tỷ số Win/Ubu |
|---|---|---:|---:|---:|---:|---:|
| `SHAKE-256` (Baseline) | `hash` | `1 KiB` | $3.16 \pm 0.002$ | $5.09 \pm 0.11$ | $316{,}075$ / $197{,}218$ | $1.61\times$ |
| `SHAKE-256` (Baseline) | `hash` | `16 KiB` | $42.18 \pm 0.05$ | $65.29 \pm 0.91$ | $23{,}706$ / $15{,}337$ | $1.55\times$ |
| `SHAKE-256` (Baseline) | `hash` | `1 MiB` | $2{,}597.83 \pm 5.35$ | $3{,}987.09 \pm 49.89$ | $384.9$ / $251.1$ | $1.53\times$ |
| `SHAKE-256` (Baseline) | `hash` | `8 MiB` | $20{,}642.19 \pm 35.69$ | $31{,}612.56 \pm 462.64$ | $48.4$ / $31.7$ | $1.53\times$ |
| `SHA-256` (Baseline) | `hash` | `8 MiB` | $17{,}163.86 \pm 41.19$ | $44{,}661.75 \pm 586.82$ | $58.3$ / $22.4$ | $2.60\times$ |
| `ML-DSA-44` | `keygen` | — | $123.20 \pm 0.28$ | $189.23 \pm 4.80$ | $8{,}117$ / $5{,}304$ | $1.54\times$ |
| `ML-DSA-44` | `sign` | `1 KiB` | $682.43 \pm 6.13$ | $1{,}118.74 \pm 65.91$ | $1{,}466$ / $912.1$ | $1.64\times$ |
| `ML-DSA-44` | `sign` | `16 KiB` | $759.59 \pm 12.53$ | $1{,}111.98 \pm 40.23$ | $1{,}319$ / $906.8$ | $1.46\times$ |
| `ML-DSA-44` | `sign` | `1 MiB` | $3{,}491.24 \pm 54.21$ | $5{,}354.42 \pm 219.06$ | $286.9$ / $188.6$ | $1.53\times$ |
| `ML-DSA-44` | `sign` | `8 MiB` | $23{,}133.63 \pm 85.61$ | $39{,}420.11 \pm 2{,}534.96$ | $43.2$ / $26.0$ | $1.70\times$ |
| `ML-DSA-44` | `verify` | `1 KiB` | $140.77 \pm 2.44$ | $207.10 \pm 5.77$ | $7{,}116$ / $4{,}852$ | $1.47\times$ |
| `ML-DSA-44` | `verify` | `16 KiB` | $186.23 \pm 1.34$ | $293.13 \pm 16.26$ | $5{,}372$ / $3{,}462$ | $1.57\times$ |
| `ML-DSA-44` | `verify` | `1 MiB` | $3{,}018.39 \pm 17.89$ | $4{,}448.49 \pm 141.95$ | $331.4$ / $226.3$ | $1.47\times$ |
| `ML-DSA-44` | `verify` | `8 MiB` | $22{,}631.93 \pm 45.54$ | $36{,}011.22 \pm 1{,}305.98$ | $44.2$ / $28.0$ | $1.59\times$ |
| `ML-DSA-65` | `keygen` | — | $224.59 \pm 0.75$ | $413.83 \pm 21.69$ | $4{,}453$ / $2{,}459$ | $1.84\times$ |
| `ML-DSA-65` | `sign` | `1 KiB` | $1{,}245.01 \pm 72.98$ | $1{,}784.37 \pm 56.26$ | $818.3$ / $564.1$ | $1.43\times$ |
| `ML-DSA-65` | `sign` | `8 MiB` | $22{,}993.92 \pm 129.45$ | $36{,}498.57 \pm 1{,}045.57$ | $43.5$ / $27.5$ | $1.59\times$ |
| `ML-DSA-65` | `verify` | `1 KiB` | $309.39 \pm 19.02$ | $407.38 \pm 18.78$ | $3{,}333$ / $2{,}490$ | $1.32\times$ |
| `ML-DSA-65` | `verify` | `8 MiB` | $22{,}024.53 \pm 105.74$ | $37{,}405.48 \pm 2{,}772.38$ | $45.4$ / $27.4$ | $1.70\times$ |
| `ML-DSA-87` | `keygen` | — | $314.73 \pm 0.69$ | $556.78 \pm 17.89$ | $3{,}177$ / $1{,}808$ | $1.77\times$ |
| `ML-DSA-87` | `sign` | `1 KiB` | $1{,}275.21 \pm 10.35$ | $2{,}279.13 \pm 86.93$ | $784.5$ / $443.0$ | $1.79\times$ |
| `ML-DSA-87` | `sign` | `8 MiB` | $22{,}612.36 \pm 84.65$ | $38{,}465.15 \pm 2{,}890.88$ | $44.2$ / $26.1$ | $1.70\times$ |
| `ML-DSA-87` | `verify` | `1 KiB` | $327.43 \pm 0.17$ | $597.95 \pm 18.79$ | $3{,}054$ / $1{,}683$ | $1.83\times$ |
| `ML-DSA-87` | `verify` | `8 MiB` | $23{,}018.65 \pm 25.99$ | $40{,}061.21 \pm 2{,}591.37$ | $43.4$ / $25.6$ | $1.74\times$ |

![ML-DSA Ubuntu](../Output/ubuntu/plots/ubuntu_mldsa_latency.png)
![ML-DSA Windows](../Output/windows/plots/windows_mldsa_latency.png)

### 4.5 Biểu đồ Kích thước và Đối chiếu Đa nền tảng
![PQC Sizes](../Output/ubuntu/plots/ubuntu_pqc_sizes.png)
![Cross-OS Ratio](../Output/compare/compare_latency_ratio.png)
![Cross-OS Throughput](../Output/compare/compare_throughput_ops.png)

---

## 5. Phân tích Chuyên sâu, So sánh với Mật mã Cổ điển và Bonus B

1. **Sự áp đảo của chi phí băm SHAKE-256 trên thông điệp lớn:**
   Trên Ubuntu, SHAKE-256 chỉ chiếm **$0.46\%$** thời gian ký `ML-DSA-44` tại `1 KiB` (`3.16 µs / 682.43 µs`) và **$2.25\%$** thời gian xác thực (`3.16 µs / 140.77 µs`). Khi tăng payload lên `16 KiB -> 1 MiB -> 8 MiB`, tỷ trọng SHAKE-256 tăng lần lượt từ **$5.55\% \to 74.41\% \to 89.23\%$** (khi ký) và **$22.65\% \to 86.07\% \to 91.21\%$** (khi xác thực). Tại `8 MiB`, cả ba biến thể `ML-DSA-44/65/87` đều hội tụ về cùng ngưỡng thông lượng **$\sim 346\text{–}354\text{ MiB/s}$** trên Ubuntu (và **$\sim 205\text{–}224\text{ MiB/s}$** trên Windows) do nghẽn cổ chai thuộc về hoán vị `Keccak-f[1600]` chứ không còn nằm ở đại số mạng lưới.

2. **Đối chiếu thực nghiệm với Lab 5 (ECDSA / RSA-PSS) và Lab 3 (RSA-3072) trên cùng phần cứng:**
   - **ML-DSA-44 vs. ECDSA-P256 & RSA-PSS-3072 (Ubuntu):** `ML-DSA-44 verify` (`140.77 µs`, `7,116 ops/s`) nhanh hơn `ECDSA-P256 verify` (`2,138.45 µs`, `468 ops/s` ở Lab 5) tới **$15.2\times$**, đồng thời chỉ chậm hơn `RSA-PSS-3072 verify` (`42.27 µs`) khoảng **$3.3\times$**. Ngược lại, kích thước chữ ký `ML-DSA-44` (`2,420 B`) lớn gấp **$37.8\times$** `ECDSA-P256` (`64 B`) và **$6.3\times$** `RSA-PSS-3072` (`384 B`). Ở `8 MiB`, `ML-DSA-44 sign` (`23.13 ms`) thậm chí nhanh hơn `ECDSA-P256` dùng SHA-256 trên bộ cài đặt không có `sha_ni` (`26.39 ms`).
   - **ML-KEM-512 vs. RSA-3072 OAEP (Lab 3):** `ML-KEM-512 keygen` (`28.79 µs` Ubuntu / `74.61 µs` Windows) nhanh hơn **sinh khóa RSA-3072** (`209.82 ms` Ubuntu / `180.62 ms` Windows) tới **$7{,}288\times$** trên Ubuntu và **$2{,}421\times$** trên Windows, mở ra khả năng cấp khóa phiên ephemeral tức thời cho Forward Secrecy. Khâu giải gói `ML-KEM-512 decaps` (`28.53 µs`) cũng nhanh hơn giải mã `RSA-3072` (`2.15 ms`) khoảng **$75.4\times$**.

3. **Chênh lệch hiệu năng Windows MSVC vs. Ubuntu GCC:**
   Ubuntu GCC `15.2.0` vượt trội nhất quán với tỷ số `Win/Ubu` trong khoảng **`1.32x–1.84x`** đối với `ML-DSA` và **`2.30x–3.23x`** đối với `ML-KEM` (tốc độ sinh khóa và đóng/mở gói của ML-KEM trên Ubuntu đạt độ ổn định rất cao với bán kính CI95 hẹp $\le 0.15\text{ }\mu\text{s}$). Nguyên nhân chính gồm khác biệt tối ưu hóa vòng lặp NTT nội tại giữa GCC 15.2 `-O3` và MSVC 19.51 `/O2`, chi phí lịch biểu/nhiễu nền hệ điều hành trên Windows, và bộ cấp phát bộ nhớ của thư viện chuẩn.

4. **Phân tích Timing Variance (Bonus B) và Phân bố Rejection Sampling (`signdist`):**
   - **Bonus B (`ML-KEM-512`):** Trên cả 5 nhóm đầu vào (`valid_ciphertext`, `ct_bitflip_first_byte`, `ct_bitflip_last_byte`, `ct_random_bytes`, `wrong_private_key`), độ trễ trung bình giữ ổn định đồng đều ở mức **`29.55–29.60 µs`** (Ubuntu, chênh lệch $< 0.17\%$) và **`69.55–70.44 µs`** (Windows, các khoảng CI 95% đều chồng lấp), xác nhận thực thi **hằng thời gian (constant-time)** của cơ chế từ chối ngầm Fujisaki–Okamoto trong OpenSSL 4.0.2.
   - **Bonus B (`ML-DSA-44 verify`):** Nhóm `sig_bitflip_last_byte` bị từ chối nhanh hơn **$-95.01\%$** trên Ubuntu (`6.90 µs` vs. `138.30 µs`) và **$-93.18\%$** trên Windows (`16.62 µs` vs. `243.73 µs`). Nguyên nhân là vùng cuối chữ ký ML-DSA chứa **hint vector $h$** (mã hóa vị trí và tổng trọng số $\le \omega = 80$); bộ kiểm tra giải nén hint trên đầu vào công khai thoát sớm trước khi thực thi phép nhân NTT, tương tự hành vi kiểm tra miền $r$ trên ECDSA nhưng không gây rò rỉ khóa bí mật vì chữ ký hoàn toàn công khai.
   - **Phân bố Rejection Sampling (`signdist`):** Trên Ubuntu, chế độ `deterministic_same_message` có độ lệch chuẩn rất nhỏ (`Mean = 755.41 µs`, `SD = 11.98 µs`, `CI95 ± 0.53 µs`) do luôn đi qua đúng một số vòng lặp từ chối cố định cho cặp `(khóa, thông điệp)` duy nhất; trong khi `hedged_same_message` (`Mean = 686.01 µs`, `Median = 518.14 µs`, `SD = 468.10 µs`) và `deterministic_varying_messages` (`Mean = 665.38 µs`, `Median = 514.53 µs`, `SD = 461.75 µs`) có phân phối lệch phải điển hình của phép thử hình học (chấp nhận ngay ở vòng đầu trong $\sim 515\text{ }\mu\text{s}$ nhưng có đuôi dài khi bị từ chối nhiều lần).

![Timing Variance Ubuntu](../Output/ubuntu/plots/ubuntu_timing_variance.png)
![Timing Variance Windows](../Output/windows/plots/windows_timing_variance.png)
![Signdist Ubuntu](../Output/ubuntu/plots/ubuntu_signdist.png)
![Signdist Windows](../Output/windows/plots/windows_signdist.png)

---

## 6. Kết luận và Hạn chế Kỹ thuật

Lab 6 đã hoàn thành đầy đủ bộ tiêu chuẩn **FIPS 203 (ML-KEM)** và **FIPS 204 (ML-DSA)** cùng chứng chỉ JSON PQ, kiểm thử **51/51 KAT**, **19/19 Catch2 (17,486 assertions)**, biên dịch và vượt qua CTest trên cả **4 tổ hợp trình biên dịch** (`MSVC`, `MinGW-w64 GCC`, `Windows Clang`, `Ubuntu GCC`), đồng thời đo lường đầy đủ thống kê 95% Student-$t$ CI đa nền tảng. Hạn chế hiện tại gồm: (1) chứng chỉ JSON tối giản dùng cấu trúc tên miền đơn cấp (`PQ-CA`) thay cho ASN.1 X.509 v3 đa tầng có CRL/OCSP; (2) mô-đun `formula-demo` chỉ mang tính học thuật đối chiếu bit-for-bit, chưa áp dụng kỹ thuật tối ưu hóa AVX2/hợp ngữ hằng thời gian mức công nghiệp; và (3) bộ vector KAT sử dụng mẫu kiểm chuẩn dẫn xuất từ triển khai tham chiếu Python chuẩn FIPS 203/204 tương thích trực tiếp với định dạng ACVP.
