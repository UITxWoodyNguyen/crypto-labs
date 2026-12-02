// sha256_extend.hpp - EDUCATIONAL: a from-scratch SHA-256 whose internal state can be
// re-loaded from a published digest, demonstrating why  MAC = H(k || m)  is broken for
// Merkle-Damgard hashes.  Use ONLY on test keys in an offline sandbox (Lab 4 ethics notice).
//
// Why it works:  SHA-256's digest *is* its final internal state (h0..h7, no output
// truncation / finalisation function).  Anyone holding H(k||m) and |k||m| can therefore
// (1) compute the padding the hash appended internally, (2) load the digest back into
// the state registers, and (3) keep compressing attacker-chosen data m'.
// The result equals H(k || m || pad || m') without ever learning k.
//
// NOT for production use: not constant-time-audited, not a replacement for OpenSSL.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace le {

using Bytes = std::vector<uint8_t>;
using Digest32 = std::array<uint8_t, 32>;

class Sha256 {
 public:
  Sha256() { reset(); }

  // Resume hashing from a previously published digest.
  // `processed_bytes` = number of bytes already absorbed *including* the padding
  // (always a multiple of 64 because padding completes the final block).
  static Sha256 from_digest(const Digest32& d, uint64_t processed_bytes) {
    Sha256 s;
    for (int i = 0; i < 8; ++i)
      s.h_[i] = (uint32_t)d[4 * i] << 24 | (uint32_t)d[4 * i + 1] << 16 | (uint32_t)d[4 * i + 2] << 8 | d[4 * i + 3];
    s.total_ = processed_bytes;
    s.buflen_ = 0;
    return s;
  }

  void update(const uint8_t* p, size_t n) {
    total_ += n;
    while (n) {
      size_t take = std::min(n, 64 - buflen_);
      std::memcpy(buf_ + buflen_, p, take);
      buflen_ += take; p += take; n -= take;
      if (buflen_ == 64) { compress(buf_); buflen_ = 0; }
    }
  }
  void update(const Bytes& b) { update(b.data(), b.size()); }
  void update(const std::string& s) { update(reinterpret_cast<const uint8_t*>(s.data()), s.size()); }

  Digest32 finalize() {
    uint64_t bits = total_ * 8;
    uint8_t pad[72] = {0x80};
    size_t padlen = (buflen_ < 56) ? 56 - buflen_ : 120 - buflen_;
    uint64_t keep_total = total_;
    update(pad, padlen);
    uint8_t lenb[8];
    for (int i = 0; i < 8; ++i) lenb[i] = (uint8_t)(bits >> (56 - 8 * i));
    update(lenb, 8);
    total_ = keep_total;
    Digest32 out;
    for (int i = 0; i < 8; ++i) {
      out[4 * i] = (uint8_t)(h_[i] >> 24); out[4 * i + 1] = (uint8_t)(h_[i] >> 16);
      out[4 * i + 2] = (uint8_t)(h_[i] >> 8); out[4 * i + 3] = (uint8_t)h_[i];
    }
    return out;
  }

 private:
  uint32_t h_[8];
  uint8_t buf_[64];
  size_t buflen_ = 0;
  uint64_t total_ = 0;

  void reset() {
    static const uint32_t iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::memcpy(h_, iv, sizeof iv);
    buflen_ = 0; total_ = 0;
  }
  static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

  void compress(const uint8_t* blk) {
    static const uint32_t K[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64];
    for (int i = 0; i < 16; ++i)
      w[i] = (uint32_t)blk[4 * i] << 24 | (uint32_t)blk[4 * i + 1] << 16 | (uint32_t)blk[4 * i + 2] << 8 | blk[4 * i + 3];
    for (int i = 16; i < 64; ++i) {
      uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4], f = h_[5], g = h_[6], h = h_[7];
    for (int i = 0; i < 64; ++i) {
      uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
      uint32_t ch = (e & f) ^ (~e & g);
      uint32_t t1 = h + S1 + ch + K[i] + w[i];
      uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
      uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      uint32_t t2 = S0 + maj;
      h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h_[0] += a; h_[1] += b; h_[2] += c; h_[3] += d; h_[4] += e; h_[5] += f; h_[6] += g; h_[7] += h;
  }
};

inline Digest32 sha256(const Bytes& data) {
  Sha256 s; s.update(data); return s.finalize();
}

// Merkle-Damgard padding for a message of `msg_len` bytes: 0x80 || 0x00* || bitlen(64-bit BE)
inline Bytes md_padding(uint64_t msg_len) {
  Bytes p;
  p.push_back(0x80);
  while ((msg_len + p.size() + 8) % 64 != 0) p.push_back(0x00);
  uint64_t bits = msg_len * 8;
  for (int i = 7; i >= 0; --i) p.push_back((uint8_t)(bits >> (8 * i)));
  return p;
}

struct Forgery {
  Bytes glue_padding;     // pad(|k|+|m|)
  Bytes forged_message;   // m || pad || m'
  Digest32 forged_mac;    // H(k || m || pad || m')
  uint64_t state_bytes;   // bytes the resumed state has already absorbed
};

// The attack. Inputs are all public/attacker-known: m, H(k||m), |k|, m'.  No key needed.
inline Forgery length_extend(const Bytes& m, const Digest32& mac, size_t key_len, const Bytes& append) {
  Forgery f;
  uint64_t orig_len = (uint64_t)key_len + m.size();
  f.glue_padding = md_padding(orig_len);
  f.state_bytes = orig_len + f.glue_padding.size();            // multiple of 64
  Sha256 s = Sha256::from_digest(mac, f.state_bytes);          // <- internal state recovered from digest
  s.update(append);
  f.forged_mac = s.finalize();
  f.forged_message = m;
  f.forged_message.insert(f.forged_message.end(), f.glue_padding.begin(), f.glue_padding.end());
  f.forged_message.insert(f.forged_message.end(), append.begin(), append.end());
  return f;
}

}  // namespace le
