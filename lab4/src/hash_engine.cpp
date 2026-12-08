#include "hash_engine.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <memory>
#include <openssl/err.h>
#include <openssl/evp.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace lab4 {

// --------------------------------------------------------------------------
// Algorithm registry
// --------------------------------------------------------------------------
static const std::vector<AlgoInfo>& registry() {
  static const std::vector<AlgoInfo> r = {
      {"sha224", "SHA2-224", false, 28, false},
      {"sha256", "SHA2-256", false, 32, false},
      {"sha384", "SHA2-384", false, 48, false},
      {"sha512", "SHA2-512", false, 64, false},
      {"sha3-224", "SHA3-224", false, 28, false},
      {"sha3-256", "SHA3-256", false, 32, false},
      {"sha3-384", "SHA3-384", false, 48, false},
      {"sha3-512", "SHA3-512", false, 64, false},
      {"shake128", "SHAKE-128", true, 0, false},
      {"shake256", "SHAKE-256", true, 0, false},
      // Legacy: only reachable with --allow-legacy (needed to *demonstrate* the attacks).
      {"md5", "MD5", false, 16, true},
      {"sha1", "SHA1", false, 20, true},
  };
  return r;
}

const AlgoInfo& lookup_algo(const std::string& name, bool allow_legacy) {
  for (const auto& a : registry()) {
    if (a.name == name) {
      if (a.legacy && !allow_legacy)
        throw Error(EXIT_USAGE, "algorithm '" + name +
                                    "' is cryptographically broken (collision attacks); "
                                    "refusing. Use --allow-legacy for attack demonstrations only.");
      return a;
    }
  }
  throw Error(EXIT_USAGE, "unsupported algorithm identifier: '" + name + "'");
}

std::vector<std::string> supported_algos() {
  std::vector<std::string> v;
  for (const auto& a : registry())
    if (!a.legacy) v.push_back(a.name);
  return v;
}

size_t resolve_outlen(const AlgoInfo& a, size_t outlen) {
  if (a.xof) {
    if (outlen == 0) throw Error(EXIT_USAGE, "--outlen <bytes> is mandatory for " + a.name);
    if (outlen > kMaxXofLen) throw Error(EXIT_USAGE, "--outlen exceeds the 1 MiB safety cap");
    return outlen;
  }
  if (outlen != 0 && outlen != a.digest_len)
    throw Error(EXIT_USAGE, "--outlen is only valid for SHAKE (" + a.name + " has a fixed " +
                                std::to_string(a.digest_len) + "-byte output)");
  return a.digest_len;
}

IoMode parse_io_mode(const std::string& s) {
  if (s == "stream") return IoMode::Stream;
  if (s == "mmap") return IoMode::Mmap;
  throw Error(EXIT_USAGE, "unsupported I/O mode '" + s + "' (use stream|mmap)");
}

// --------------------------------------------------------------------------
// Hasher (RAII over EVP_MD_CTX)
// --------------------------------------------------------------------------
struct EvpMdDeleter { void operator()(EVP_MD* p) const { EVP_MD_free(p); } };
struct EvpCtxDeleter { void operator()(EVP_MD_CTX* p) const { EVP_MD_CTX_free(p); } };

struct Hasher::Impl {
  std::unique_ptr<EVP_MD, EvpMdDeleter> md;
  std::unique_ptr<EVP_MD_CTX, EvpCtxDeleter> ctx;
  bool xof = false;
  size_t outlen = 0;
  bool finished = false;
};

static void throw_ossl(const char* what) {
  unsigned long e = ERR_get_error();
  char buf[256] = {0};
  if (e) ERR_error_string_n(e, buf, sizeof buf);
  ERR_clear_error();
  throw Error(EXIT_CRYPTO, std::string(what) + (e ? std::string(": ") + buf : ""));
}

Hasher::Hasher(const AlgoInfo& algo, size_t outlen) : impl_(new Impl) {
  impl_->outlen = resolve_outlen(algo, outlen);
  impl_->xof = algo.xof;
  impl_->md.reset(EVP_MD_fetch(nullptr, algo.openssl_name, nullptr));
  if (!impl_->md) { delete impl_; throw_ossl("EVP_MD_fetch failed"); }
  impl_->ctx.reset(EVP_MD_CTX_new());
  if (!impl_->ctx || EVP_DigestInit_ex(impl_->ctx.get(), impl_->md.get(), nullptr) != 1) {
    delete impl_;
    throw_ossl("EVP_DigestInit_ex failed");
  }
}

Hasher::~Hasher() { delete impl_; }

void Hasher::update(const uint8_t* p, size_t n) {
  if (impl_->finished) throw Error(EXIT_CRYPTO, "Hasher reused after finalize");
  if (n && EVP_DigestUpdate(impl_->ctx.get(), p, n) != 1) throw_ossl("EVP_DigestUpdate failed");
}

Bytes Hasher::finalize() {
  if (impl_->finished) throw Error(EXIT_CRYPTO, "Hasher finalized twice");
  impl_->finished = true;
  Bytes out(impl_->outlen);
  if (impl_->xof) {
    if (EVP_DigestFinalXOF(impl_->ctx.get(), out.data(), out.size()) != 1)
      throw_ossl("EVP_DigestFinalXOF failed");
  } else {
    unsigned int n = 0;
    if (EVP_DigestFinal_ex(impl_->ctx.get(), out.data(), &n) != 1) throw_ossl("EVP_DigestFinal_ex failed");
    out.resize(n);
  }
  return out;
}

Bytes hash_bytes(const AlgoInfo& a, const uint8_t* p, size_t n, size_t outlen) {
  Hasher h(a, outlen);
  h.update(p, n);
  return h.finalize();
}

// --------------------------------------------------------------------------
// File hashing
// --------------------------------------------------------------------------
static uint64_t hash_stream(Hasher& h, const std::string& path) {
  auto p = u8path_of(path);
  std::error_code ec;
  if (!std::filesystem::is_regular_file(p, ec))
    throw Error(EXIT_IO, "not a readable regular file: " + path);
  std::ifstream f(p, std::ios::binary);
  if (!f) throw Error(EXIT_IO, "cannot open input file: " + path);
  std::vector<char> buf(kStreamBuf);  // fixed memory regardless of file size
  uint64_t total = 0;
  while (f) {
    f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    std::streamsize got = f.gcount();
    if (got > 0) {
      h.update(reinterpret_cast<const uint8_t*>(buf.data()), static_cast<size_t>(got));
      total += static_cast<uint64_t>(got);
    }
  }
  if (f.bad()) throw Error(EXIT_IO, "read error while hashing: " + path);
  return total;
}

#ifdef _WIN32
static std::wstring widen(const std::string& u8) {
  if (u8.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, u8.data(), (int)u8.size(), nullptr, 0);
  if (n <= 0) throw Error(EXIT_IO, "path is not valid UTF-8");
  std::wstring w((size_t)n, L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, u8.data(), (int)u8.size(), &w[0], n);
  return w;
}

static uint64_t hash_mmap(Hasher& h, const std::string& path) {
  struct H { HANDLE h; ~H() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); } };
  H file{CreateFileW(widen(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                     FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr)};
  if (file.h == INVALID_HANDLE_VALUE) throw Error(EXIT_IO, "cannot open input file: " + path);
  LARGE_INTEGER sz;
  if (!GetFileSizeEx(file.h, &sz)) throw Error(EXIT_IO, "cannot stat: " + path);
  uint64_t size = static_cast<uint64_t>(sz.QuadPart);
  if (size == 0) return 0;  // cannot map an empty file
  H map{CreateFileMappingW(file.h, nullptr, PAGE_READONLY, 0, 0, nullptr)};
  if (!map.h) throw Error(EXIT_IO, "CreateFileMapping failed: " + path);
  for (uint64_t off = 0; off < size; off += kMmapWindow) {  // window is a multiple of 64 KiB
    uint64_t len = std::min<uint64_t>(kMmapWindow, size - off);
    void* v = MapViewOfFile(map.h, FILE_MAP_READ, (DWORD)(off >> 32), (DWORD)(off & 0xFFFFFFFFu), (SIZE_T)len);
    if (!v) throw Error(EXIT_IO, "MapViewOfFile failed: " + path);
    try { h.update(static_cast<const uint8_t*>(v), (size_t)len); }
    catch (...) { UnmapViewOfFile(v); throw; }
    UnmapViewOfFile(v);
  }
  return size;
}
#else
static uint64_t hash_mmap(Hasher& h, const std::string& path) {
  struct Fd { int fd; ~Fd() { if (fd >= 0) ::close(fd); } };
  Fd f{::open(path.c_str(), O_RDONLY)};
  if (f.fd < 0) throw Error(EXIT_IO, "cannot open input file: " + path);
  struct stat st;
  if (::fstat(f.fd, &st) != 0 || !S_ISREG(st.st_mode))
    throw Error(EXIT_IO, "not a readable regular file: " + path);
  uint64_t size = static_cast<uint64_t>(st.st_size);
  for (uint64_t off = 0; off < size; off += kMmapWindow) {  // window is a multiple of any page size
    uint64_t len = std::min<uint64_t>(kMmapWindow, size - off);
    void* v = ::mmap(nullptr, (size_t)len, PROT_READ, MAP_PRIVATE, f.fd, (off_t)off);
    if (v == MAP_FAILED) throw Error(EXIT_IO, "mmap failed: " + path);
    ::madvise(v, (size_t)len, MADV_SEQUENTIAL);
    try { h.update(static_cast<const uint8_t*>(v), (size_t)len); }
    catch (...) { ::munmap(v, (size_t)len); throw; }
    ::munmap(v, (size_t)len);
  }
  return size;
}
#endif

HashResult hash_file(const AlgoInfo& a, const std::string& path, size_t outlen, IoMode mode) {
  Hasher h(a, outlen);
  HashResult r;
  r.bytes_processed = (mode == IoMode::Mmap) ? hash_mmap(h, path) : hash_stream(h, path);
  r.digest = h.finalize();
  return r;
}

uint32_t recommended_ops_per_block(uint64_t file_size_bytes) {
  if (file_size_bytes == 0) return kMaxAutoOpsPerBlock;
  uint64_t ops = kBenchTargetBlockBytes / file_size_bytes;
  ops = std::clamp<uint64_t>(ops, 1, kMaxAutoOpsPerBlock);
  return static_cast<uint32_t>(ops);
}

void generate_synthetic_file(const std::string& path, uint64_t size_bytes, uint64_t seed) {
  // Synthetic benchmark payload ONLY: deterministic xorshift64 (never use for keys/IVs/nonces).
  if (seed == 0) throw Error(EXIT_USAGE, "synthetic data seed must be non-zero");
  if (size_bytes == 0) throw Error(EXIT_USAGE, "synthetic file size must be >= 1 byte");
  if (size_bytes > kMaxSyntheticFileBytes)
    throw Error(EXIT_USAGE, "synthetic file size exceeds the 16 GiB safety cap");

  std::ofstream f(u8path_of(path), std::ios::binary | std::ios::trunc);
  if (!f) throw Error(EXIT_IO, "cannot create synthetic data file: " + path);

  std::vector<uint8_t> buf(kStreamBuf);
  uint64_t x = seed;
  uint64_t remaining = size_bytes;
  while (remaining > 0) {
    const size_t chunk = static_cast<size_t>(std::min<uint64_t>(remaining, buf.size()));
    size_t pos = 0;
    while (pos < chunk) {
      x ^= x << 13;
      x ^= x >> 7;
      x ^= x << 17;
      const size_t take = std::min<size_t>(8, chunk - pos);
      for (size_t k = 0; k < take; ++k) {
        buf[pos + k] = static_cast<uint8_t>((x >> (8 * k)) & 0xFFu);
      }
      pos += take;
    }
    f.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(chunk));
    if (!f) throw Error(EXIT_IO, "write error while generating synthetic file: " + path);
    remaining -= chunk;
  }
  f.flush();
  if (!f) throw Error(EXIT_IO, "flush error while generating synthetic file: " + path);
}

}  // namespace lab4
