// hash_engine.hpp - SHA-2 / SHA-3 / SHAKE on top of OpenSSL 3 EVP, with
// streamed and memory-mapped file hashing (multi-GB safe, fixed memory).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "util.hpp"

namespace lab4 {

enum class IoMode { Stream, Mmap };
IoMode parse_io_mode(const std::string& s);  // "stream" | "mmap"

struct AlgoInfo {
  std::string name;          // CLI identifier (lowercase), e.g. "sha3-256"
  const char* openssl_name;  // EVP_MD_fetch() name
  bool xof;                  // extendable-output function?
  size_t digest_len;         // bytes (0 for XOF => caller must supply --outlen)
  bool legacy;               // broken for collision resistance (MD5/SHA-1)
};

constexpr size_t kMaxXofLen = (size_t)1 << 20;  // 1 MiB cap on SHAKE output
constexpr size_t kStreamBuf = (size_t)1 << 20;  // 1 MiB fixed read buffer
constexpr uint64_t kMmapWindow = (uint64_t)256 << 20;  // 256 MiB mapped window
constexpr uint64_t kDefaultBenchSeed = 0x9E3779B97F4A7C15ULL;
constexpr uint64_t kBenchTargetBlockBytes = (uint64_t)128 << 20;  // ~128 MiB per timed block
constexpr uint32_t kMaxAutoOpsPerBlock = 1000;
constexpr uint64_t kMaxSyntheticFileBytes = (uint64_t)16 << 30;  // 16 GiB safety cap

// Adaptive ops/block for file hashing benchmarks: small files repeat up to 1000 ops/block,
// while multi-MiB/GiB files target ~128 MiB per timed block (clamped to [1, 1000]).
uint32_t recommended_ops_per_block(uint64_t file_size_bytes);

// Deterministic xorshift64 file generator for repeatable cross-OS benchmarks ONLY
// (NEVER use for cryptographic keys, IVs, or nonces).
void generate_synthetic_file(const std::string& path, uint64_t size_bytes, uint64_t seed = kDefaultBenchSeed);

// Fail-closed lookup: unknown id, or legacy id without allow_legacy => Error(EXIT_USAGE).
const AlgoInfo& lookup_algo(const std::string& name, bool allow_legacy = false);
std::vector<std::string> supported_algos();

// Validates (algo, outlen) combination and returns the effective output length.
//  - XOF: outlen mandatory, 1..kMaxXofLen
//  - fixed-size: outlen omitted (0) or exactly digest_len
size_t resolve_outlen(const AlgoInfo& a, size_t outlen);

class Hasher {
 public:
  Hasher(const AlgoInfo& algo, size_t outlen);
  ~Hasher();
  Hasher(const Hasher&) = delete;
  Hasher& operator=(const Hasher&) = delete;
  void update(const uint8_t* p, size_t n);
  Bytes finalize();

 private:
  struct Impl;
  Impl* impl_;
};

struct HashResult {
  Bytes digest;
  uint64_t bytes_processed = 0;
};

Bytes hash_bytes(const AlgoInfo& a, const uint8_t* p, size_t n, size_t outlen = 0);
inline Bytes hash_bytes(const AlgoInfo& a, const std::string& s, size_t outlen = 0) {
  return hash_bytes(a, reinterpret_cast<const uint8_t*>(s.data()), s.size(), outlen);
}
HashResult hash_file(const AlgoInfo& a, const std::string& path, size_t outlen, IoMode mode);

}  // namespace lab4
