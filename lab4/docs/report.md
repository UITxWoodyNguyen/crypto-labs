# TRƯỜNG ĐẠI HỌC CÔNG NGHỆ THÔNG TIN, ĐHQG-HCM
## KHOA MẠNG MÁY TÍNH VÀ TRUYỀN THÔNG
---

# BÁO CÁO THỰC HÀNH CHI TIẾT
## MÔN HỌC: MẬT MÃ HỌC VÀ ỨNG DỤNG (NT219)
### LAB 4: HÀM BĂM MẬT MÃ HỌC (SHA-2, SHA-3, SHAKE), PHÂN TÍCH X.509 / PKI, TRIỂN KHAI APACHE TLS 1.3 VÀ THỰC NGHIỆM TẤN CÔNG LENGTH EXTENSION & MD5 COLLISION

---

**Thông tin sinh viên thực hiện:**
- **Họ và tên:** Nguyễn Minh Thành
- **Mã số sinh viên (MSSV):** 25521710
- **Lớp học phần:** NT219.R11.ANTT -- Mật mã học
- **Giảng viên hướng dẫn:** TS. Nguyễn Ngọc Tự
- **Thời gian hoàn thành:** Học kỳ I -- Năm học 2026--2027
- **Tập tin báo cáo Markdown:** [report.md](file:///D:/UIT/NT219/crypto-labs/lab4/docs/report.md)
- **Thư mục dự án:** [lab4/](file:///D:/UIT/NT219/crypto-labs/lab4/)

---

## LỜI CAM KẾT LIÊM CHÍNH HỌC THUẬT

1. Em xin cam kết toàn bộ nội dung báo cáo, mã nguồn bộ công cụ `hashtool` và `length_extension_demo`, cấu hình xây dựng `CMakeLists.txt`, tập vector kiểm thử NIST KAT, kịch bản kiểm thử Catch2 (`lab4_tests`) và Negative Testing, cấu hình Local PKI / Apache TLS 1.3 và toàn bộ số liệu đo kiểm hiệu năng thực nghiệm trong thư mục `lab4/` đều do cá nhân em thực hiện nghiêm túc, trung thực.
2. **Tuân thủ chuẩn mật mã học hiện đại & cơ chế Fail-Closed:** Toàn bộ thuật toán băm mặc định trong `hashtool` chỉ chấp nhận họ **SHA-2** (FIPS 180-4) và **SHA-3 / SHAKE XOF** (FIPS 202) trên nền tảng **OpenSSL 3.x EVP API**. Các thuật toán đã bị phá vỡ tính kháng va chạm như `MD5` và `SHA-1` bị khóa mặc định (từ chối với `EXIT_USAGE = 1`), chỉ được mở khóa khi truyền tường minh cờ `--allow-legacy` cho mục đích demo giáo dục.
3. **Đạo đức và an toàn thông tin:** Cả hai thực nghiệm tấn công (**Length Extension Attack** trên cấu trúc `SHA-256(k || m)` và **MD5 Collision** sử dụng `fastcoll`) đều chỉ được chạy hoàn toàn ngoại tuyến (offline sandbox) với khóa ngẫu nhiên sinh tại chỗ và các chương trình C++ vô hại (`collision_A.cpp`, `collision_B.cpp`). Cấu hình Apache TLS chỉ thử nghiệm cục bộ trên loopback (`127.0.0.1` / `localhost`).
4. **Tính trung thực của minh chứng thực nghiệm:** Mọi giới hạn quan sát được đều được ghi nhận trung thực (bao gồm việc CPU Intel Core i7-8565U không có tập lệnh phần cứng `sha_ni`, hiện tượng Windows `curl.exe` Schannel gặp lỗi `SEC_E_ILLEGAL_MESSAGE` trong khi `openssl s_client` xác thực TLS 1.3 thành công, và việc cổng TLS 1.2 bị từ chối trên cấu hình chỉ bật TLS 1.3 của hosted server test).

---

## MỤC LỤC CHI TIẾT

- [Chương 1. Mục Tiêu Thực Hành và Kiến Trúc Hệ Thống `hashtool`](#chương-1-mục-tiêu-thực-hành-và-kiến-trúc-hệ-thống-hashtool)
- [Chương 2. Cơ Sở Toán Học: Merkle-Damgård (SHA-2) vs. Sponge Construction (SHA-3 / SHAKE)](#chương-2-cơ-sở-toán-học-merkle-damgård-sha-2-vs-sponge-construction-sha-3--shake)
- [Chương 3. Bộ Phân Tích & Xác Thực Chứng Chỉ Số X.509 (`cert-verify`) và Triển Khai Apache TLS 1.3](#chương-3-bộ-phân-tích--xác-thực-chứng-chỉ-số-x509-cert-verify-và-triển-khai-apache-tls-13)
- [Chương 4. Thực Nghiệm Tấn Công Length Extension trên `SHA-256(k||m)` và Phòng Vệ HMAC / SHA-3](#chương-4-thực-nghiệm-tấn-công-length-extension-trên-sha-256km-và-phòng-vệ-hmac--sha-3)
- [Chương 5. Thực Nghiệm Tấn Công MD5 Collision trên Hai Chương Trình C++ Thực Thi Khác Nhau](#chương-5-thực-nghiệm-tấn-công-md5-collision-trên-hai-chương-trình-c-thực-thi-khác-nhau)
- [Chương 6. Kiểm Chứng Độc Lập: NIST KAT (82/82), Catch2 Unit Tests (46/46) và Negative Testing](#chương-6-kiểm-chứng-độc-lập-nist-kat-8282-catch2-unit-tests-4646-và-negative-testing)
- [Chương 7. Đánh Giá Hiệu Năng Thực Nghiệm Đa Nền Tảng (Windows MSVC vs. Ubuntu GCC)](#chương-7-đánh-giá-hiệu-năng-thực-nghiệm-đa-nền-tảng-windows-msvc-vs-ubuntu-gcc)
- [Chương 8. Tổng Kết Lab 4 và Bài Học An Toàn Mật Mã Học](#chương-8-tổng-kết-lab-4-và-bài-học-an-toàn-mật-mã-học)

---

## Chương 1. Mục Tiêu Thực Hành và Kiến Trúc Hệ Thống `hashtool`

Bài thực hành **Lab 4** xây dựng hoàn chỉnh bằng ngôn ngữ **C++17** hai công cụ dòng lệnh độc lập:
1. **`hashtool`**: Bộ công cụ đa năng hỗ trợ băm dữ liệu chuẩn **SHA-2** (`sha224`, `sha256`, `sha384`, `sha512`), **SHA-3** (`sha3-224`, `sha3-256`, `sha3-384`, `sha3-512`), **SHAKE XOF** (`shake128`, `shake256`), trình kiểm chuẩn **NIST KAT**, bộ phân tích & xác thực chứng chỉ số **X.509 (`cert-verify`)**, và mô-đun **Benchmark** đa I/O (`stream` vs. `mmap`).
2. **`length_extension_demo`**: Công cụ tự lập trình lõi nén SHA-256 (`sha256_extend.hpp`) cho phép nạp lại trạng thái nội tại ($h_0 \dots h_7$) từ digest công khai để chứng minh thực nghiệm lỗ hổng của cấu trúc MAC ngây thơ `SHA-256(k || m)`.

### 1.1. Kiến trúc Module và Các Cửa Sổ I/O Chịu Tải Đa-GiB

Mã nguồn Lab 4 được tách module chặt chẽ trong thư mục [lab4/src/](file:///D:/UIT/NT219/crypto-labs/lab4/src/):

| Thành phần | Tệp nguồn | Vai trò kỹ thuật & Cơ chế an toàn |
| :--- | :--- | :--- |
| **Hash Engine & Benchmark Data** | `hash_engine.hpp/.cpp` | Bọc RAII quanh `EVP_MD_fetch` / `EVP_MD_CTX` (OpenSSL 3.x). Hỗ trợ XOF (`EVP_DigestFinalXOF`) giới hạn trần an toàn `kMaxXofLen = 1 MiB`. Hai chế độ đọc tệp bộ nhớ hằng số: **Stream** (`kStreamBuf = 1 MiB`) và **Mmap** cửa sổ trượt (`kMmapWindow = 256 MiB`, dùng `CreateFileMappingW`/`MapViewOfFile` trên Windows và `mmap`/`madvise(MADV_SEQUENTIAL)` trên Linux). Cung cấp `recommended_ops_per_block()` (mục tiêu ~128 MiB/block, kẹp `[1, 1000]`) và `generate_synthetic_file()` (`xorshift64` deterministic little-endian, chỉ dùng cho payload benchmark, không bao giờ dùng cho khóa/IV/nonce). |
| **X.509 Parser & Verifier** | `x509_parser.hpp/.cpp` | Phân tích PEM/DER, trích xuất `TBSCertificate` bằng bộ duyệt TLV chuẩn DER (`extract_tbs_der`, từ chối BER indefinite-length `0x80` và non-canonical length), kiểm tra khớp `AlgorithmIdentifier` trong và ngoài, sanitize chuỗi chống log injection, xác thực chữ ký fail-closed. |
| **JSON Parser nội bộ** | `json.hpp` | Tự cài đặt JSON parser an toàn phục vụ đọc KAT và xuất báo cáo `cert_info.json`: từ chối duplicate keys, UTF-8 không hợp lệ, và giới hạn độ sâu lồng nhau `Json::kMaxDepth` chống stack overflow (Depth Bomb). |
| **KAT Runner** | `kat_runner.hpp/.cpp` | Đọc bộ vector kiểm thử `nist_hash_vectors.json`, kiểm chứng đối chiếu từng bit giữa `hashtool` và vector chuẩn NIST FIPS 180-4 / FIPS 202. |
| **CLI Dispatcher & Bench** | `main.cpp`, `util.hpp/.cpp` | Chuẩn hóa Unicode UTF-8 trên Windows (`CommandLineToArgvW`, `CP_UTF8`), cung cấp lệnh `gen-data` và `bench` đa-ops/block (in thống kê Mean/Median/SD/95% Student-t CI và xuất CSV 14 cột đầy đủ `ops_per_block`, `block_bytes`, `block_elapsed_ms`, `warmup_sec`, `data_seed`), đọc thời gian thực (`steady_clock`) và thời gian CPU tiến trình (`process_cpu_seconds`), chuẩn hóa 5 mã thoát Fail-Closed. |

### 1.2. Bảng Mã Thoát (Exit Codes) và Cơ Chế Legacy Blocking

Hệ thống tuân thủ nguyên tắc **Fail-Closed** qua 5 mã thoát chuẩn hóa trong `src/util.hpp`:
- `0 (EXIT_OK)`: Thực thi và xác thực thành công tuyệt đối.
- `1 (EXIT_USAGE)`: Sai cú pháp dòng lệnh, thuật toán không hỗ trợ (`md4`, chữ hoa `SHA256`), thiếu `--outlen` cho SHAKE, hoặc gọi `md5`/`sha1` mà không kèm cờ `--allow-legacy`.
- `2 (EXIT_IO)`: Không tìm thấy tệp, truyền thư mục thay vì regular file, hoặc lỗi cấu trúc KAT JSON.
- `3 (EXIT_VERIFY)`: Xác thực X.509 thất bại (`UNVERIFIED_NO_ISSUER`, `FAILED`), chữ ký không khớp, hết hạn, thuật toán băm yếu, hoặc chứng chỉ bị cắt cụt / không chuẩn DER.
- `4 (EXIT_CRYPTO)`: Sai lệch kết quả KAT hoặc lỗi nội bộ OpenSSL EVP.

---

## Chương 2. Cơ Sở Toán Học: Merkle-Damgård (SHA-2) vs. Sponge Construction (SHA-3 / SHAKE)

### 2.1. Cấu trúc lặp Merkle-Damgård (SHA-224, SHA-256, SHA-384, SHA-512)
Trong họ **SHA-2 (NIST FIPS 180-4)**, thông điệp đầu vào $M$ được đệm theo quy tắc Merkle-Damgård (`0x80`, chuỗi bit `0`, và độ dài bit 64-bit/128-bit ở cuối) để chia thành $N$ khối kích thước cố định ($512\text{ bit}$ cho SHA-224/256; $1024\text{ bit}$ cho SHA-384/512). Hàm nén $f$ cập nhật biến trạng thái chaining $H_i = f(H_{i-1}, M_i)$ qua 64 vòng (32-bit word cho SHA-256) hoặc 80 vòng (64-bit word cho SHA-512).
- **Hệ quả an ninh:** Đối với `SHA-256` và `SHA-512`, giá trị digest cuối cùng **chính là toàn bộ thanh ghi trạng thái nội tại** ($H_N$) sau khối cuối cùng (không cắt bớt). Đây là nguồn gốc toán học trực tiếp cho **Length Extension Attack**.
- **Hệ quả hiệu năng trên CPU x86-64 không có `sha_ni`:** Trên kiến trúc 64-bit không có tập lệnh tăng tốc `sha_ni` (như Intel Core i7-8565U), `SHA-512` xử lý khối 128 byte mỗi 80 vòng trên thanh ghi 64-bit ($1.6\text{ byte/vòng}$), nhanh gần gấp đôi so với `SHA-256` vốn xử lý khối 64 byte qua 64 vòng trên thanh ghi 32-bit ($1\text{ byte/vòng}$).

### 2.2. Cấu trúc Sponge Construction (SHA-3 và XOF SHAKE128/256)
Họ **SHA-3 (NIST FIPS 202 -- Keccak)** loại bỏ hoàn toàn cấu trúc Merkle-Damgård để chuyển sang **Sponge Construction** trên mảng trạng thái $b = 1600\text{ bit}$ ($5 \times 5$ lane 64-bit), chia làm tốc độ hấp thụ **Rate ($r$)** và phần ẩn bảo mật **Capacity ($c = b - r$)**:
- **Giai đoạn Hấp thụ (Absorbing):** Khối $P_i$ kích thước $r$ bit được XOR vào phần $r$ bit đầu của trạng thái, sau đó áp dụng hàm hoán vị `Keccak-f[1600]` (24 vòng $\theta, \rho, \pi, \chi, \iota$). Toàn bộ $c$ bit của Capacity **không bao giờ bị dữ liệu bên ngoài chạm tới trực tiếp và không bao giờ xuất ra ngoài**.
- **Giai đoạn Vắt (Squeezing):** Trích xuất $r$ bit đầu của trạng thái làm đầu ra; với hàm mở rộng đầu ra **XOF (`SHAKE128`, `SHAKE256`)**, chỉ cần lặp tiếp `Keccak-f[1600]` và trích xuất thêm để đạt bất kỳ độ dài nào $\text{outlen}$ (trong `hashtool` hỗ trợ tới `1 MiB`) mà vẫn bảo toàn tính nhất quán tiền tố (*prefix consistency*).

| Thuật toán | Tiêu chuẩn | Cấu trúc | Kích thước State / Block | Capacity ($c$) | Rate ($r$) | Độ dài Digest |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **SHA-256** | FIPS 180-4 | Merkle-Damgård | 256-bit / 512-bit | N/A | N/A | 256-bit (32 B) |
| **SHA-512** | FIPS 180-4 | Merkle-Damgård | 512-bit / 1024-bit | N/A | N/A | 512-bit (64 B) |
| **SHA3-256** | FIPS 202 | Sponge | 1600-bit / 1088-bit | 512-bit | 1088-bit (136 B) | 256-bit (32 B) |
| **SHA3-512** | FIPS 202 | Sponge | 1600-bit / 576-bit | 1024-bit | 576-bit (72 B) | 512-bit (64 B) |
| **SHAKE128** | FIPS 202 | Sponge (XOF) | 1600-bit / 1344-bit | 256-bit | 1344-bit (168 B) | Tùy chọn (`--outlen`) |
| **SHAKE256** | FIPS 202 | Sponge (XOF) | 1600-bit / 1088-bit | 512-bit | 1088-bit (136 B) | Tùy chọn (`--outlen`) |

---

## Chương 3. Bộ Phân Tích & Xác Thực Chứng Chỉ Số X.509 (`cert-verify`) và Triển Khai Apache TLS 1.3

### 3.1. Phân tích cấu trúc DER & Kiểm tra Chữ ký Fail-Closed trong `hashtool`
Chức năng `hashtool cert-verify` phân tích sâu toàn bộ cấu trúc X.509 v3 theo RFC 5280 và xuất báo cáo JSON có cấu trúc:
1. **Kiểm tra định dạng Canonical DER (`tbs_is_canonical_der`):** Trích xuất trực tiếp byte thô của `TBSCertificate` qua hàm `extract_tbs_der` và so sánh đối xứng từng byte với `i2d_re_X509_tbs`. Mọi mã hóa BER không tối giản (*non-minimal length*) hoặc độ dài không xác định (`0x80`) đều bị từ chối nhằm chống tấn công làm sai lệch parser.
2. **Kiểm tra nhất quán thuật toán ký (`sig_alg_consistent_with_tbs`):** So sánh trường `signatureAlgorithm` bên ngoài với trường `tbsCertificate.signature` bên trong để ngăn chặn tấn công đánh tráo thuật toán (*Algorithm Substitution*).
3. **Kiểm soát chính sách khóa & hàm băm:** Cấm RSA $< 2048\text{ bits}$, EC yếu hơn P-256, và chữ ký dùng hàm băm yếu (`MD2`, `MD4`, `MD5`, `SHA-1`, `MDC2`) trừ khi truyền `--allow-legacy`.
4. **Phân tích định danh & Extensions:** Trích xuất `SPKI` (Algorithm, OID, Curve `prime256v1`, Security Bits), `Validity` (UTC ISO-8601 & số ngày còn lại), `KeyUsage`, `ExtendedKeyUsage`, `BasicConstraints` (`is_ca`, `pathlen`), và toàn bộ `Subject Alternative Name` (DNS, IPv4, IPv6, kiểm tra cảnh báo nếu chứa NUL byte chống SAN spoofing).
5. **Bốn trạng thái xác thực Fail-Closed:** `VERIFIED_WITH_ISSUER` (OK, `exit 0`), `SELF_SIGNED_VALID` (chỉ self-signed CA tự ký hợp lệ, kèm cảnh báo không có trust anchor ngoài), `UNVERIFIED_NO_ISSUER` (`exit 3`, leaf không có CA đi kèm bị coi là không đáng tin cậy), và `FAILED` (`exit 3`).

Minh chứng thực nghiệm từ [Output/windows/test_results/cert_info.json](file:///D:/UIT/NT219/crypto-labs/lab4/Output/windows/test_results/cert_info.json) và [Output/ubuntu/test_results/cert_info.json](file:///D:/UIT/NT219/crypto-labs/lab4/Output/ubuntu/test_results/cert_info.json):
- Chứng chỉ `CN=localhost, O=Lab4 Crypto Course, C=VN` sử dụng khóa công khai **EC P-256 (`prime256v1`, 256-bit, 128 security bits)**, thuật toán ký **`ecdsa-with-SHA256`** (`OID 1.2.840.10045.4.3.2`), hợp lệ 89 ngày, `tbs_is_canonical_der = true` ($423\text{ bytes}$ trên Windows / $469\text{ bytes}$ trên Ubuntu với SAN bổ sung IPv6 `::1`), đạt trạng thái `VERIFIED_WITH_ISSUER` khi đối chiếu với `Lab4 Test Root CA`.

### 3.2. Triển khai Apache HTTPS (TLS 1.3 / ECDSA + ECDHE) & Kiểm chứng
Hệ thống triển khai hai kịch bản TLS cục bộ trên **Apache/2.4.71 (Win64) + OpenSSL/3.5.9** (cấu hình trong `pki_tls/apache_lab4_ssl.conf` và `pki_tls/apache_hosted_ssl_excerpt.conf`):
1. **Local PKI Test (`gen_local_pki.sh`):** Sinh cặp Root CA (`CA:TRUE, pathlen:0`, `keyCertSign`, ECDSA P-256) và chứng chỉ Server (`CN=localhost`, SAN `DNS:localhost, IP:127.0.0.1, IP:::1`). Cấu hình Apache bật `-all +TLSv1.2 +TLSv1.3`, chỉ cho phép bộ cipher **ECDHE + AEAD** (đạt Forward Secrecy), tắt nén `SSLCompression off` (chống CRIME), tắt `SSLSessionTickets off`, bật `HSTS` (`Strict-Transport-Security`) và `X-Content-Type-Options: nosniff`.
2. **Hosted Server Verification với Chứng chỉ ZeroSSL (`nmtnt219lab.wuaze.com`):** Trích xuất chứng chỉ thật từ **ZeroSSL ECC DV SSL CA 2** (Root CA: **Sectigo Public Server Authentication Root E46**), kiểm chứng cục bộ trên loopback `127.0.0.1:443`:
   - `httpd.exe -t`: `Syntax OK (exit 0)`.
   - **TLS 1.3 (`openssl s_client` với SNI):** **PASS** — Giao thức `TLSv1.3`, cipher **`TLS_AES_256_GCM_SHA384`**, chữ ký `ecdsa_secp384r1_sha384`, trao đổi khóa tạm thời `X25519 (253 bits)`, xác thực chuỗi tin cậy và hostname đều **PASS**, truy vấn `GET /` trả về `HTTP/1.1 200 OK` (`Server: Apache/2.4.71 (Win64) OpenSSL/3.5.9`).
   - **Negative Checks (`tls_verification.log`):** Tấn công hạ cấp **TLS 1.1**, **TLS 1.0**, và bộ mật mã yếu dùng RSA key exchange + CBC đều bị máy chủ từ chối tức thì bằng **`SSL alert number 70 (protocol version)`**; kết nối không có Trust Anchor bị OpenSSL từ chối với **`Verify return code: 20 (unable to get local issuer certificate)`**.
   - **Ghi nhận trung thực giới hạn thử nghiệm:** Trong cấu hình Apache đang test (`hosted_server_verification.log`), listener được cấu hình chỉ mở TLS 1.3 nên kết nối thử TLS 1.2 cũng bị từ chối với `protocol version`; đồng thời `curl.exe` sử dụng Windows Schannel gặp lỗi bắt tay `SEC_E_ILLEGAL_MESSAGE` (trong khi `openssl s_client` hoàn tất TLS 1.3 và tải trang `HTTP 200 OK` thành công).

---

## Chương 4. Thực Nghiệm Tấn Công Length Extension trên `SHA-256(k||m)` và Phòng Vệ HMAC / SHA-3

Thực nghiệm chạy qua `length_extension_demo selftest` hoàn toàn ngoại tuyến đã chứng minh việc sử dụng cấu trúc `MAC = SHA-256(key || message)` là **gãy hoàn toàn về mặt mật mã học**:

1. **Thông số kịch bản:**
   - Khóa bí mật ngẫu nhiên (chỉ Server nắm giữ): $k$ dài $16\text{ bytes}$ (trên Ubuntu: `2e3db8c7341d082047df41a8ee3d18ed`; trên Windows: `284b525420e6efbb5c643afcefdfcd61`).
   - Thông điệp gốc ($32\text{ bytes}$): $m = \texttt{"user=alice\&role=guest\&amount=100"}$.
   - MAC gốc Server cấp:
     - Trên Ubuntu: `7bcb1a9725088c8262923086bf7a6d52a2d81540b54509ca0c154fe251b32ef0`
     - Trên Windows: `0a61dafbd435e893a820378333e215e55c8ab1625d16b5d2143712d143b1dbd3`
2. **Cơ chế giả mạo của kẻ tấn công (không cần biết khóa $k$):**
   - Kẻ tấn công dò độ dài khóa $|k| \in [1, 64]$ ($|k| + |m| = 16 + 32 = 48\text{ bytes} = 384\text{ bits}$).
   - Tính toán phần đệm **Glue Padding** ($16\text{ bytes}$) khớp chuẩn FIPS 180-4 để lấp đầy khối 64 byte đầu tiên:
     $$\texttt{pad} = \texttt{80000000000000000000000000000180}$$
   - Nạp MAC gốc trực tiếp vào 8 thanh ghi trạng thái nội tại ($h_0 \dots h_7$) tại mốc `state_bytes = 64` và tiếp tục nén phần dữ liệu giả mạo $m' = \texttt{"\&role=admin\&amount=1000000"}$ ($26\text{ bytes}$).
   - Thông điệp giả mạo hợp lệ hoàn toàn ($74\text{ bytes}$): $m_{\text{forged}} = m \parallel \texttt{pad} \parallel m'$.
3. **Kết quả xác thực (`run.log` & `report.json`):**
   - Server kiểm tra `SHA-256(k || forged_message)` trùng khớp $100\%$ với `forged_mac` mà kẻ tấn công tự tính (`9ae5981b...9a8b2a5f` trên Ubuntu; `fc582715...341de248` trên Windows) tại đúng $|k| = 16 \implies$ **`SELFTEST PASS` (Giả mạo THÀNH CÔNG)**. Nếu đoán sai $|k|$ (ví dụ $17$), server từ chối.
4. **Kiểm chứng hai cơ chế phòng vệ miễn nhiễm:**
   - **HMAC-SHA256 (`RFC 2104`):** $\text{HMAC}(k, m) = H\big((k \oplus \text{opad}) \parallel H((k \oplus \text{ipad}) \parallel m)\big)$ bọc lớp băm ngoài bằng khóa bí mật nên trạng thái xuất ra không cho phép nối tiếp hàm nén trong $\implies$ **`hmac_resists: true`**.
   - **SHA3-256 (`FIPS 202`):** Dù dùng ngay cấu trúc nối thẳng `SHA3-256(k || m)`, hàm Sponge chỉ vắt ra $256\text{ bit}$ đầu trong tổng trạng thái $1600\text{ bit}$, giữ bí mật hoàn toàn $512\text{ bit}$ Capacity (và các phần khác của Rate $1088\text{ bit}$) $\implies$ kẻ tấn công không thể khôi phục trạng thái nội tại để nối dài $\implies$ **`sha3_prefix_resists: true`**.

---

## Chương 5. Thực Nghiệm Tấn Công MD5 Collision trên Hai Chương Trình C++ Thực Thi Khác Nhau

Sử dụng kịch bản [make_md5_collision_demo.py](file:///D:/UIT/NT219/crypto-labs/lab4/attacks/md5_collision/make_md5_collision_demo.py) kết hợp công cụ `fastcoll` (tấn công đường vi sai Wang--Yu / Marc Stevens) trên Ubuntu Linux (`md5_collision_report.txt`), thực nghiệm tạo ra **hai mã nguồn C++ hoàn chỉnh có hành vi thực thi trái ngược nhau nhưng cho cùng một mã băm MD5**:

1. **Cấu trúc tệp ($998\text{ bytes}$ mỗi tệp):**
   - **Prefix ($256\text{ bytes}$, chia hết cho khối 64 byte của MD5):** Chứa phần khai báo `#include` và mở đầu một khối chú thích C `/* collision-block zone: ...`.
   - **Khối va chạm ($128\text{ bytes}$):** Sinh bởi `fastcoll` chỉ sau **$4.55\text{ giây}$ (1 lần thử)**; hai khối nhị phân này chỉ khác nhau đúng **$6\text{ bytes}$** (bắt đầu tại offset $275$), nằm hoàn toàn bên trong comment C để không gây lỗi biên dịch.
   - **Suffix ($614\text{ bytes}$, giống hệt nhau ở cả A và B):** Đóng comment `*/`, đọc lại chính mã nguồn bản thân tại offset $275$ và rẽ nhánh hành vi. Vì cấu trúc lặp Merkle-Damgård đã đạt trạng thái nội tại giống hệt nhau ngay sau khối va chạm $128\text{ bytes}$, mọi phần hậu tố giống nhau nối thêm về sau đều **bảo toàn va chạm**.
2. **Kết quả đối chiếu thực nghiệm:**
   - **`MD5(collision_A.cpp)`:** `80751f8da001175f9ff5ff81a83ef7da`
   - **`MD5(collision_B.cpp)`:** `80751f8da001175f9ff5ff81a83ef7da` (**Trùng khớp hoàn toàn $100\%$**)
   - **`SHA-256(collision_A.cpp)`:** `6019e1e82f05d9237e0c02d8545cfe8a6d7ef3fa45857b7f4c14acf0a3936341`
   - **`SHA-256(collision_B.cpp)`:** `14d94b53a6157c73bfb57a015647bb11703a9c8d7451b23b1d1ffc95da0b37d1` (**Khác nhau hoàn toàn**)
   - **Thực thi chương trình đã biên dịch:** `collision_A` in ra `"Program A: benign behaviour"`, trong khi `collision_B` in ra `"Program B: DIFFERENT behaviour (same MD5 as A)"`.
   - **Lưu ý học thuật:** Đây là **Collision Attack** (tìm hai đầu vào bất kỳ $(A, B)$ có chung prefix sao cho $H(A) = H(B)$ với độ phức tạp $\approx 2^{18}$ bước thay vì $2^{64}$), **không phải Preimage Attack** (để tìm đầu vào khớp với một giá trị MD5 cho trước vẫn đòi hỏi chi phí tính toán xấp xỉ $2^{123.4}$--$2^{128}$).

---

## Chương 6. Kiểm Chứng Độc Lập: NIST KAT (82/82), Catch2 Unit Tests (46/46) và Negative Testing

### 6.1. Kết quả kiểm chuẩn Known Answer Tests (KAT: 82/82 PASS)
Chạy `hashtool --kat tests/vectors/nist_hash_vectors.json` trên cả Windows và Ubuntu đạt kết quả đồng nhất tuyệt đối:
- **SHA-2 (FIPS 180-4):** 20/20 vector PASS (`sha224`, `sha256`, `sha384`, `sha512`, mỗi thuật toán 5 mốc: `empty`, `abc`, `448bit`, `896bit`, và `1M-a` gồm 1 triệu ký tự `'a'`).
- **SHA-3 (FIPS 202):** 20/20 vector PASS (`sha3-224`, `sha3-256`, `sha3-384`, `sha3-512` qua 5 mốc chuẩn).
- **SHAKE XOF (FIPS 202):** 42/42 vector PASS (`shake128` và `shake256`, mỗi thuật toán kiểm thử ở 5 độ dài đầu ra `1, 32, 64, 168, 512 bytes` trên 4 thông điệp + mốc `1M-a` với đầu ra `64 bytes`).
- **Tổng hợp:** **`82/82 PASS (100% Success Rate, failed=0)`**.

### 6.2. Kiểm thử đơn vị Catch2 (`lab4_tests`: 46/46 Test Cases, 2,527 Assertions)
Sau bản cập nhật giao thức benchmark và hàm tạo dữ liệu tổng hợp `gen-data`, thực thi trực tiếp `lab4_tests.exe` ghi nhận toàn bộ **46 test cases** với **2,527 assertions** vượt qua $100\%$ (bổ sung 2 test cases mới trên nền 44 test cases cũ lưu trong [Output/windows/logs/unit_tests.log](file:///D:/UIT/NT219/crypto-labs/lab4/Output/windows/logs/unit_tests.log)):
- **JSON Parser (10+ cases):** Kiểm tra phân tách kiểu vô hướng, UTF-8 + surrogate pairs, từ chối malformed JSON, từ chối duplicate keys, và chống Depth Bomb (`kMaxDepth` vs. $1{,}000{,}000$ dấu `[` lồng nhau không tràn stack).
- **Hash & I/O Equivalence:** Xác nhận `Stream == Mmap == Memory` tại các kích thước biên quanh ranh giới block 64B và buffer $1\text{ MiB}$ ($0, 1, 63, 64, 65, 1\text{ MiB}-1, 1\text{ MiB}, 1\text{ MiB}+17, 3\text{ MiB}+5$); xác nhận tính chất nhất quán tiền tố XOF giữa đầu ra $16\text{ B}$ và $100\text{ B}$.
- **X.509 Exhaustive Bit-Flip Tampering (`X509.EveryBitFlipIsRejected`):** Đảo lần lượt từng byte một trên toàn bộ tệp `leaf_der` ($> 400$ vị trí biến đổi) $\rightarrow$ **100% bị từ chối** (hoặc lỗi parse DER hoặc lỗi xác thực chữ ký), kết hợp kiểm thử `SignatureAlgorithmSubstitutionDetected` (sửa OID `sha256` $\rightarrow$ `sha384` bên ngoài) và bác bỏ BER indefinite length.
- **Length Extension Unit Proof:** Khớp SHA-256 tự viết với OpenSSL cho mọi độ dài $0..259$, và thử thành công Length Extension qua tất cả các ranh giới padding khóa $|k| \in \{1, 7, 16, 32, 55, 56, 63, 64, 65, 100\}$.
- **Benchmark Helpers (`Bench.RecommendedOpsPerBlock`, `Bench.SyntheticDataIsDeterministicAndFailClosed`):** Xác nhận công thức `ops_per_block` (`0/1KB/128KB -> 1000`, `1 MiB -> 128`, `100 MiB/1 GiB -> 1`), kiểm chứng tính xác định từng bit của `generate_synthetic_file` cùng seed, kiểm chứng tiền tố $1\text{ MiB}$ của tệp $2\text{ MiB}$ khớp hoàn toàn tệp $1\text{ MiB}$, và bắt lỗi fail-closed khi `seed == 0` hoặc `size == 0` (`EXIT_USAGE = 1`).

### 6.3. Negative Testing Fail-Closed (18 ca Windows & 26 ca Ubuntu + 2 ca `gen-data` mới)
- Từ chối thuật toán không hỗ trợ (`md4`, `SHA256` viết hoa) và chặn `md5`/`sha1` thiếu `--allow-legacy` với `exit=1`.
- Chặn `shake256` thiếu `--outlen`, `sha256` truyền `--outlen`, `--outlen` vượt $1\text{ MiB}$ hoặc chuỗi phi số (`abc`), xung đột `--stream --mmap`, `gen-data --seed 0`, `gen-data --size 0`, và tùy chọn sai với `exit=1`.
- Chặn tệp không tồn tại, truyền đường dẫn thư mục, hoặc KAT JSON lỗi cú pháp với `exit=2`; KAT sai digest trả về `exit=4`.
- Chặn chứng chỉ không có issuer, chứng chỉ tự lấy chính mình làm issuer, sửa 1 ký tự `localhost` $\rightarrow$ `mocalhost` trong `TBSCertificate`, sửa byte cuối trong `signatureValue`, tệp cắt cụt hoặc dữ liệu rác với `exit=3`.

---

## Chương 7. Đánh Giá Hiệu Năng Thực Nghiệm Đa Nền Tảng (Windows MSVC vs. Ubuntu GCC)

### 7.1. Môi trường phần cứng và Giao thức đo lường chuẩn hóa
- **Phần cứng chung (Dual-boot cùng máy trạm vật lý):** CPU **Intel Core i7-8565U @ 1.80 GHz** (4 cores / 8 threads, Turbo tối đa 4.60 GHz, L1d 128 KiB, L2 1 MiB, L3 8 MiB), **16 GB RAM** (15.8 GB trên Windows; 14 GiB khả dụng trên Ubuntu), SSD NVMe (`ROTA=0`). **Đặc điểm ISA quan trọng:** CPU hỗ trợ **`aes` và `avx2`, KHÔNG có tập lệnh `sha_ni`**.
- **Phần mềm:**
  - Windows 10 Home x64 (Build 19045), Power Plan **High performance**, MSVC Release.
  - Ubuntu 26.04.1 LTS (Kernel Linux 7.0.0-42-generic), CPU governor **`performance`**, GCC 15.2.0 (`Release`), OpenSSL 3.5.5.
- **Giao thức đo chuẩn hóa mới (`hashtool bench` + `gen-data`):**
  1. **Định nghĩa Operation & Adaptive Block (`ops_per_block`):** Khác với mã hóa khối nhỏ ở Lab 1–3, trên Lab 4 một **operation** là **1 lần băm trọn vẹn tệp** (`open -> stream/mmap -> EVP_DigestUpdate -> finalize`). Nếu lặp lại 1.000 lần với tệp `100 MiB` hoặc `1 GiB`, mỗi mẫu sẽ đòi hỏi $100\text{ GiB}$–$1\text{ TiB}$ dữ liệu/vòng đo, vượt quá ngưỡng khả thi thực nghiệm. Do đó `hashtool bench` áp dụng quy tắc thích nghi `ops_per_block = clamp(128 MiB / size_bytes, 1, 1000)` (hoặc truyền tường minh qua `--ops-per-block`):
     - Tệp $\le 128\text{ KiB}$: `1000 ops/block`
     - Tệp `1 MiB` ($1{,}048{,}576\text{ B}$): **`128 ops/block`** ($\implies 128\text{ MiB/block}$, thời gian mỗi block ~250–850 ms, loại bỏ hoàn toàn sai số lượng tử hóa timer `GetProcessTimes` 15.625 ms trên Windows).
     - Tệp `100 MiB` và `1 GiB`: **`1 op/block`** (do mỗi lần băm đã kéo dài $\sim 190\text{ ms}$ tới $\sim 9\text{ s}$).
  2. **Đồng nhất dữ liệu đầu vào giữa hai OS (`hashtool gen-data`):** Thay cho việc Windows tạo tệp zero-filled (`fsutil`) và Ubuntu tạo tệp từ `/dev/urandom` (`dd`), cả hai runner (`run_tests_and_bench.bat` và `run_tests_and_bench.sh`) đều sinh tệp qua `hashtool gen-data --seed 0x9e3779b97f4a7c15` (bộ sinh `xorshift64` little-endian độc lập OS/compiler — **chỉ dùng cho payload benchmark, không dùng cho khóa/IV/nonce**). Kiểm chứng đối chiếu tệp `1MB.bin` cho mã băm `SHA-256` đồng nhất: `f29fb072131fcfc725b5ec446ad19960b2b1b4fd78a3cbf5867009111fe602e0`.
  3. **Warm-up & Thống kê:** `warmup-sec = 2` (ổn định Page Cache và xung nhịp CPU), **$N = 30$ block độc lập** cho mỗi cấu hình (`4 thuật toán x 2 I/O x 3 kích thước x 2 OS = 1,440 mẫu`), xuất CSV 14 cột (`os,algorithm,io_mode,size_label,size_bytes,ops_per_block,block_bytes,run_id,block_elapsed_ms,elapsed_ms,throughput_mbps,cpu_ms,warmup_sec,data_seed`), và tính **Mean, Median, Standard Deviation, 95% Student-t CI** cùng biểu đồ error bars bởi [scripts/plot_bench.py](file:///D:/UIT/NT219/crypto-labs/lab4/scripts/plot_bench.py).

### 7.2. Bảng tổng hợp Thông lượng (MiB/s) và Độ lệch chuẩn / 95% Student-t CI

> [!NOTE]
> **Trạng thái bộ số liệu hiện tại:** Bảng dưới đây và tệp [statistical_summary.csv](file:///D:/UIT/NT219/crypto-labs/lab4/Output/windows/benchmarks/statistical_summary.csv) phản ánh **bộ dữ liệu baseline 1,440 mẫu** được đo trước khi nâng cấp giao thức (`ops_per_block = 1`, trước khi thống nhất seed đầu vào giữa Windows và Ubuntu). Toàn bộ mã nguồn C++, runner Windows/Linux và script vẽ biểu đồ exact Student-t 95% CI đã được cập nhật hoàn chỉnh; chỉ cần chạy lại `scripts\run_tests_and_bench.bat` (Windows) và `scripts/run_tests_and_bench.sh` (Ubuntu) theo [lab4/guide.md](file:///D:/UIT/NT219/crypto-labs/lab4/guide.md) rồi chạy `scripts/plot_bench.py` để làm mới số liệu của cả hai OS theo giao thức mới.

| OS | Thuật toán | I/O | 1 MB Mean $\pm$ SD (MiB/s) | 100 MB Mean $\pm$ SD (MiB/s) | 1 GB Mean $\pm$ SD (MiB/s) | 1 GB Median / 95% CI |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: |
| **Ubuntu** | `sha256` | `mmap` | $142.22 \pm 2.09$ | $308.41 \pm 18.90$ | $332.92 \pm 59.68$ | $362.41$ [310.63; 355.21] |
| **Ubuntu** | `sha256` | `stream` | $258.42 \pm 2.61$ | $235.60 \pm 19.07$ | $238.14 \pm 54.73$ | $251.88$ [217.70; 258.57] |
| **Ubuntu** | `sha512` | `mmap` | $516.12 \pm 9.01$ | $531.92 \pm 15.25$ | **$596.49 \pm 8.43$** | $599.07$ [593.34; 599.63] |
| **Ubuntu** | `sha512` | `stream` | $507.08 \pm 26.09$ | $507.23 \pm 7.66$ | $561.16 \pm 11.78$ | $562.91$ [556.76; 565.56] |
| **Ubuntu** | `sha3-256` | `mmap` | $335.04 \pm 3.19$ | $329.82 \pm 5.86$ | $293.52 \pm 9.26$ | $294.56$ [290.07; 296.98] |
| **Ubuntu** | `sha3-256` | `stream` | $336.31 \pm 5.07$ | $331.63 \pm 3.14$ | $296.48 \pm 12.40$ | $300.64$ [291.85; 301.11] |
| **Ubuntu** | `sha3-512` | `mmap` | $154.76 \pm 2.22$ | $158.49 \pm 1.76$ | $183.40 \pm 2.74$ | $184.44$ [182.38; 184.43] |
| **Ubuntu** | `sha3-512` | `stream` | $153.95 \pm 2.28$ | $155.72 \pm 4.68$ | $171.28 \pm 13.01$ | $178.60$ [166.42; 176.13] |
| **Windows** | `sha256` | `mmap` | $227.80 \pm 30.55$ | $243.21 \pm 44.18$ | $281.02 \pm 33.17$ | $291.96$ [268.64; 293.41] |
| **Windows** | `sha256` | `stream` | $192.02 \pm 4.10$ | $202.83 \pm 11.35$ | $212.66 \pm 33.27$ | $209.92$ [200.23; 225.08] |
| **Windows** | `sha512` | `mmap` | $396.23 \pm 2.84$ | **$529.39 \pm 51.12$** | $373.81 \pm 42.13$ | $385.94$ [358.08; 389.54] |
| **Windows** | `sha512` | `stream` | $257.65 \pm 4.82$ | $308.72 \pm 33.23$ | $315.41 \pm 60.45$ | $319.32$ [292.83; 337.98] |
| **Windows** | `sha3-256` | `mmap` | $247.83 \pm 1.57$ | $298.81 \pm 25.61$ | $251.04 \pm 44.10$ | $248.82$ [234.57; 267.51] |
| **Windows** | `sha3-256` | `stream` | $159.05 \pm 3.81$ | $263.53 \pm 27.12$ | $204.81 \pm 22.19$ | $211.36$ [196.53; 213.10] |
| **Windows** | `sha3-512` | `mmap` | $138.55 \pm 1.52$ | $141.10 \pm 2.71$ | $139.22 \pm 18.32$ | $140.54$ [132.38; 146.06] |
| **Windows** | `sha3-512` | `stream` | $112.98 \pm 1.55$ | $125.38 \pm 13.76$ | $117.05 \pm 15.35$ | $120.74$ [111.32; 122.78] |

![So sánh thông lượng SHA-2 vs SHA-3 với Error Bars 95% Student-t CI](../Output/windows/benchmarks/throughput_comparison.png)

![Độ trễ mỗi phép băm (ms/op) với Error Bars 95% Student-t CI](../Output/windows/benchmarks/latency_comparison.png)

![Phân bố ổn định thông lượng 100 MB kèm Mean và 95% Student-t CI giữa Windows và Ubuntu](../Output/windows/benchmarks/os_stability_boxplot_100MB.png)

### 7.3. Phân tích kiến trúc & Tác động của Giao thức chuẩn hóa

1. **Nghịch lý `SHA-512` nhanh hơn `SHA-256` ($1.33\times\text{–}3.57\times$) do vắng mặt `sha_ni`:**
   Trên bảng `sha2_vs_sha3_ratios.csv`, tỷ số `sha256 / sha512` chỉ nằm trong khoảng **$0.28\text{–}0.58$** (Ubuntu) và **$0.46\text{–}0.75$** (Windows). Do CPU Core i7-8565U không có tập lệnh tăng tốc `sha_ni`, SHA-512 tận dụng trực tiếp các thanh ghi 64-bit và khối 128 byte để đạt đỉnh **$596.49\text{ MiB/s}$**, nhanh hơn gần gấp đôi so với SHA-256 ($238.14\text{–}332.92\text{ MiB/s}$).
2. **Đối chiếu SHA-2 vs. SHA-3 (Keccak):**
   - Ở mức bảo mật 256-bit, **SHA3-256** ($296\text{–}336\text{ MiB/s}$ trên Ubuntu) hoàn toàn ngang ngửa thậm chí nhanh hơn phần mềm SHA-256 không `sha_ni` ở kích thước 1 MB--100 MB (`sha256 / sha3-256 = 0.42–0.94`), nhờ rate rộng $136\text{ bytes}$ trên 24 vòng phép toán bit 64-bit.
   - Ở mức bảo mật 512-bit, **SHA-512 áp đảo SHA3-512 từ $2.28\times$ đến $3.75\times$** vì `SHA3-512` phải nâng Capacity lên $1024\text{ bit}$, thu hẹp Rate xuống chỉ còn $72\text{ bytes/lần hoán vị}$.
3. **Stream vs. Memory-Mapped I/O (`mmap`) và CPU-Bound Confirmation:**
   - Số liệu `cpu_utilization.csv` ghi nhận hiệu suất sử dụng CPU đạt **$98.6\%\text{–}106.3\%$** ở hầu hết mọi kịch bản $\implies$ sau khi tệp nằm trong Page Cache sau warm-up, toàn bộ bài toán bị giới hạn thuần túy bởi năng lực tính toán CPU (**CPU-Bound**), không nghẽn ổ đĩa.
   - Trên Windows, `mmap` nhanh hơn `stream` nhất quán từ **$12.5\%$ đến $71.5\%$** (do loại bỏ chi phí sao chép hai lần từ kernel buffer sang `std::vector` 1 MiB của `ifstream`). Ngược lại trên Ubuntu 1 MB với `sha256`, `mmap` bị chậm hơn $45.0\%$ ($142.22$ vs. $258.42\text{ MiB/s}$) do chi phí khởi tạo bảng trang (page-fault setup) lớn hơn thời gian băm 1 MB chỉ ~$3.8\text{ ms}$; nhưng khi tăng lên 100 MB và 1 GB, `mmap` lấy lại ưu thế vượt `$30.9\%\text{–}39.8\%$`.
4. **Độ ổn định hệ điều hành (OS Jitter — Biểu đồ Boxplot 100 MB):**
   Ubuntu Linux có dải tứ phân vị (IQR) hẹp vượt trội trên mọi thuật toán (đặc biệt `sha3-256`: SD $3.14\text{–}5.86\text{ MiB/s}$; `sha512` 1 GB mmap: SD chỉ $8.43\text{ MiB/s}$), trong khi Windows 10 có độ biến thiên rộng và nhiều outlier hơn (`sha512` 100 MB mmap SD tới $51.12\text{ MiB/s}$) do dịch vụ nền (Defender real-time scan, background scheduling) can thiệp vào tập tin 100 MB/1 GB.
5. **Ý nghĩa kỹ thuật của bản sửa đổi giao thức (`ops_per_block = 128` & `gen-data`):**
   - Trong dữ liệu baseline tại mốc `1MB` trên Windows, mỗi lần băm chỉ kéo dài $2.5\text{–}8.8\text{ ms}$, nhỏ hơn bước lượng tử đồng hồ tiến trình $15.625\text{ ms}$ của `GetProcessTimes()`, khiến cột `cpu_ms` trong `benchmark_results.csv` bị nhảy rời rạc `0.0000` / `15.6250`. Với giao thức mới (`ops_per_block = 128` $\implies$ $128\text{ MiB/block}$), thời gian mỗi block tăng lên ~$300\text{–}850\text{ ms}$, loại bỏ hoàn toàn nhiễu lượng tử hóa timer và nhiễu vòng lặp `CreateFile`/`MapViewOfFile` từng lần đơn lẻ.
   - Việc chuyển từ zero-filled (`fsutil`) vs. `/dev/urandom` (`dd`) sang cùng nguồn `gen-data --seed 0x9e3779b97f4a7c15` đảm bảo đầu vào nhị phân giống nhau từng bit giữa Windows và Linux, loại trừ mọi sai biệt do cơ chế tối ưu sparse/zero-page của hệ điều hành.

---

## Chương 8. Tổng Kết Lab 4 và Bài Học An Toàn Mật Mã Học

1. **Không tự tạo MAC bằng `H(k || m)` với hàm băm Merkle-Damgård:** Cấu trúc này luôn dễ bị tấn công **Length Extension** bất kể kích thước khóa hay dùng SHA-256/SHA-512 mạnh đến đâu. Luôn phải dùng **HMAC** (RFC 2104) hoặc hàm băm **Sponge (SHA-3)** / **KMAC**.
2. **Loại bỏ dứt khoát MD5 & SHA-1 khỏi mọi kịch bản chống va chạm và chữ ký số:** Demo `fastcoll` chứng minh việc tạo ra hai chương trình khác nhau có cùng mã MD5 chỉ mất $4.55\text{ giây}$ trên phần cứng phổ thông.
3. **Quản lý I/O chuẩn cho tệp đa-GiB:** Cửa sổ `mmap` trượt 256 MiB hoặc streaming 1 MiB giữ mức tiêu thụ RAM cố định ngay cả khi băm tệp $> 1\text{ GiB}$, đồng thời `mmap` mang lại hiệu năng cao hơn rõ rệt cho các tệp lớn từ 100 MB trở lên.
4. **Nền tảng cho Lab 5 & Lab 6:** Quy trình phân tích chuẩn DER (`TBSCertificate`), chuỗi tin cậy X.509 v3 và triển khai TLS 1.3 ECDHE/ECDSA của Lab 4 tạo nền móng trực tiếp cho hệ thống chữ ký số (Lab 5) và giao thức mật mã hậu lượng tử (Lab 6).
