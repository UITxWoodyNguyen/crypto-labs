#include "pq/formula_mlkem.hpp"

#include <openssl/evp.h>

#include <array>
#include <cstring>

using namespace std;

namespace pq::formula {

namespace {

constexpr int kQ = 3329;
constexpr int kN = 256;

struct Params {
  int k, eta1, eta2, du, dv;
};
Params params_for(Algo a) {
  switch (a) {
    case Algo::MlKem512: return {2, 3, 2, 10, 4};
    case Algo::MlKem768: return {3, 2, 2, 10, 4};
    case Algo::MlKem1024: return {4, 2, 2, 11, 5};
    default: throw PqError(ExitCode::AlgoMismatch, "formula-level code implements ML-KEM only");
  }
}

using Poly = array<int16_t, kN>;

// ---------------------------------------------------------------- hash functions (OpenSSL EVP) --------------
Bytes evp_hash(const EVP_MD* md, const Bytes& in, size_t outlen, bool xof) {
  EVP_MD_CTX* c = EVP_MD_CTX_new();
  Bytes out(outlen);
  bool ok = c && EVP_DigestInit_ex(c, md, nullptr) == 1 && EVP_DigestUpdate(c, in.data(), in.size()) == 1;
  if (ok) ok = xof ? (EVP_DigestFinalXOF(c, out.data(), outlen) == 1)
                   : ([&] { unsigned int n = 0; return EVP_DigestFinal_ex(c, out.data(), &n) == 1 && n == outlen; })();
  EVP_MD_CTX_free(c);
  if (!ok) throw PqError(ExitCode::Internal, "SHA-3 primitive failed");
  return out;
}
Bytes H(const Bytes& x) { return evp_hash(EVP_sha3_256(), x, 32, false); }                 // SHA3-256
Bytes G(const Bytes& x) { return evp_hash(EVP_sha3_512(), x, 64, false); }                 // SHA3-512
Bytes J(const Bytes& x) { return evp_hash(EVP_shake256(), x, 32, true); }                  // SHAKE256(., 32)
Bytes prf(int eta, const Bytes& s, uint8_t b) {                                            // SHAKE256(s||b, 64*eta)
  Bytes in;
  in.reserve(s.size() + 1);
  in.insert(in.end(), s.begin(), s.end());
  in.push_back(b);
  return evp_hash(EVP_shake256(), in, static_cast<size_t>(64 * eta), true);
}
Bytes cat(initializer_list<const Bytes*> parts) {
  size_t total = 0;
  for (const Bytes* p : parts) total += p->size();
  Bytes r;
  r.reserve(total);
  for (const Bytes* p : parts) r.insert(r.end(), p->begin(), p->end());
  return r;
}

// ---------------------------------------------------------------- modular helpers (no data-dependent branches) --
inline int16_t add_q(int a, int b) { return static_cast<int16_t>((a + b) % kQ); }
inline int16_t sub_q(int a, int b) { return static_cast<int16_t>((a - b + kQ) % kQ); }
inline int16_t mul_q(int a, int b) { return static_cast<int16_t>((a * b) % kQ); }  // constant divisor -> mul/shift

int bitrev7(int x) {
  int r = 0;
  for (int i = 0; i < 7; ++i) r |= ((x >> i) & 1) << (6 - i);
  return r;
}
int pow_q(int base, int e) {
  long long r = 1, b = base;
  while (e > 0) {
    if (e & 1) r = r * b % kQ;
    b = b * b % kQ;
    e >>= 1;
  }
  return static_cast<int>(r);
}
struct Tables {
  array<int16_t, 128> zeta{}, gamma{};
  Tables() {
    for (int i = 0; i < 128; ++i) {
      zeta[static_cast<size_t>(i)] = static_cast<int16_t>(pow_q(17, bitrev7(i)));
      gamma[static_cast<size_t>(i)] = static_cast<int16_t>(pow_q(17, 2 * bitrev7(i) + 1));
    }
  }
};
const Tables& tables() {
  static const Tables t;
  return t;
}

// ---------------------------------------------------------------- compress / encode ------------------------------
Bytes byte_encode(const Poly& f, int d) {  // Algorithm 5
  Bytes out(static_cast<size_t>(32 * d), 0);
  size_t bitpos = 0;
  for (int i = 0; i < kN; ++i)
    for (int j = 0; j < d; ++j, ++bitpos)
      out[bitpos >> 3] = static_cast<uint8_t>(out[bitpos >> 3] | (((f[static_cast<size_t>(i)] >> j) & 1) << (bitpos & 7)));
  return out;
}
Poly byte_decode(const uint8_t* in, int d) {  // Algorithm 6 (d = 12 reduces mod q)
  Poly f{};
  size_t bitpos = 0;
  for (int i = 0; i < kN; ++i) {
    int v = 0;
    for (int j = 0; j < d; ++j, ++bitpos) v |= ((in[bitpos >> 3] >> (bitpos & 7)) & 1) << j;
    f[static_cast<size_t>(i)] = static_cast<int16_t>(d == 12 ? v % kQ : v);
  }
  return f;
}

// ---------------------------------------------------------------- sampling ---------------------------------------
Poly sample_ntt(const Bytes& seed34) {  // Algorithm 7: rejection sampling from SHAKE128
  size_t outlen = 840;                  // 5 SHAKE128 blocks; doubled (and re-squeezed from the start) if ever insufficient
  for (;;) {
    const Bytes stream = evp_hash(EVP_shake128(), seed34, outlen, true);
    Poly a{};
    int j = 0;
    for (size_t p = 0; p + 3 <= stream.size() && j < kN; p += 3) {
      const int d1 = stream[p] + 256 * (stream[p + 1] & 15);
      const int d2 = (stream[p + 1] >> 4) + 16 * stream[p + 2];
      if (d1 < kQ) a[static_cast<size_t>(j++)] = static_cast<int16_t>(d1);
      if (d2 < kQ && j < kN) a[static_cast<size_t>(j++)] = static_cast<int16_t>(d2);
    }
    if (j == kN) return a;
    outlen *= 2;
  }
}
Poly sample_cbd(const Bytes& b, int eta) {  // Algorithm 8
  Poly f{};
  auto bit = [&](size_t idx) { return (b[idx >> 3] >> (idx & 7)) & 1; };
  for (int i = 0; i < kN; ++i) {
    int x = 0, y = 0;
    for (int j = 0; j < eta; ++j) {
      x += bit(static_cast<size_t>(2 * i * eta + j));
      y += bit(static_cast<size_t>(2 * i * eta + eta + j));
    }
    f[static_cast<size_t>(i)] = static_cast<int16_t>(((x - y) % kQ + kQ) % kQ);
  }
  return f;
}

Poly poly_add(const Poly& a, const Poly& b) {
  Poly r{};
  for (size_t i = 0; i < kN; ++i) r[i] = add_q(a[i], b[i]);
  return r;
}
Poly poly_sub(const Poly& a, const Poly& b) {
  Poly r{};
  for (size_t i = 0; i < kN; ++i) r[i] = sub_q(a[i], b[i]);
  return r;
}
Poly poly_mul_ntt(const Poly& a, const Poly& b) {
  Poly r{};
  multiply_ntts(a.data(), b.data(), r.data());
  return r;
}

// ---------------------------------------------------------------- K-PKE ------------------------------------------
using PolyVec = vector<Poly>;

vector<PolyVec> gen_matrix(const Bytes& rho, int k) {  // A_hat[i][j] = SampleNTT(rho || j || i)
  vector<PolyVec> A(static_cast<size_t>(k), PolyVec(static_cast<size_t>(k)));
  Bytes seed;
  seed.reserve(rho.size() + 2);
  for (int i = 0; i < k; ++i)
    for (int j = 0; j < k; ++j) {
      seed.assign(rho.begin(), rho.end());
      seed.push_back(static_cast<uint8_t>(j));
      seed.push_back(static_cast<uint8_t>(i));
      A[static_cast<size_t>(i)][static_cast<size_t>(j)] = sample_ntt(seed);
    }
  return A;
}

void kpke_keygen(const Params& P, const Bytes& d, Bytes& ek, Bytes& dk) {  // Algorithm 13
  Bytes din;
  din.reserve(d.size() + 1);
  din.insert(din.end(), d.begin(), d.end());
  din.push_back(static_cast<uint8_t>(P.k));
  const Bytes rs = G(din);
  const Bytes rho(rs.begin(), rs.begin() + 32), sigma(rs.begin() + 32, rs.end());
  const auto A = gen_matrix(rho, P.k);
  uint8_t N = 0;
  PolyVec s, e;
  s.reserve(static_cast<size_t>(P.k));
  e.reserve(static_cast<size_t>(P.k));
  for (int i = 0; i < P.k; ++i) s.push_back(sample_cbd(prf(P.eta1, sigma, N++), P.eta1));
  for (int i = 0; i < P.k; ++i) e.push_back(sample_cbd(prf(P.eta1, sigma, N++), P.eta1));
  for (Poly& p : s) ntt(p.data());
  for (Poly& p : e) ntt(p.data());
  ek.clear();
  dk.clear();
  ek.reserve(static_cast<size_t>(384 * P.k + 32));
  dk.reserve(static_cast<size_t>(384 * P.k));
  for (int i = 0; i < P.k; ++i) {
    Poly t = e[static_cast<size_t>(i)];
    for (int j = 0; j < P.k; ++j) t = poly_add(t, poly_mul_ntt(A[static_cast<size_t>(i)][static_cast<size_t>(j)], s[static_cast<size_t>(j)]));
    const Bytes enc = byte_encode(t, 12);
    ek.insert(ek.end(), enc.begin(), enc.end());
  }
  ek.insert(ek.end(), rho.begin(), rho.end());
  for (int i = 0; i < P.k; ++i) {
    const Bytes enc = byte_encode(s[static_cast<size_t>(i)], 12);
    dk.insert(dk.end(), enc.begin(), enc.end());
  }
}

Bytes kpke_encrypt(const Params& P, const Bytes& ek, const Bytes& m, const Bytes& r) {  // Algorithm 14
  PolyVec that;
  that.reserve(static_cast<size_t>(P.k));
  for (int i = 0; i < P.k; ++i) that.push_back(byte_decode(ek.data() + 384 * i, 12));
  const Bytes rho(ek.begin() + 384 * P.k, ek.begin() + 384 * P.k + 32);
  const auto A = gen_matrix(rho, P.k);
  uint8_t N = 0;
  PolyVec y, e1;
  y.reserve(static_cast<size_t>(P.k));
  e1.reserve(static_cast<size_t>(P.k));
  for (int i = 0; i < P.k; ++i) y.push_back(sample_cbd(prf(P.eta1, r, N++), P.eta1));
  for (int i = 0; i < P.k; ++i) e1.push_back(sample_cbd(prf(P.eta2, r, N++), P.eta2));
  const Poly e2 = sample_cbd(prf(P.eta2, r, N++), P.eta2);
  for (Poly& p : y) ntt(p.data());
  Bytes c;
  c.reserve(static_cast<size_t>(32 * (P.du * P.k + P.dv)));
  for (int i = 0; i < P.k; ++i) {  // u[i] = NTT^-1( sum_j A[j][i] * y[j] ) + e1[i]
    Poly acc{};
    for (int j = 0; j < P.k; ++j) acc = poly_add(acc, poly_mul_ntt(A[static_cast<size_t>(j)][static_cast<size_t>(i)], y[static_cast<size_t>(j)]));
    inv_ntt(acc.data());
    Poly u = poly_add(acc, e1[static_cast<size_t>(i)]);
    for (auto& x : u) x = static_cast<int16_t>(compress(static_cast<uint16_t>(x), P.du));
    const Bytes enc = byte_encode(u, P.du);
    c.insert(c.end(), enc.begin(), enc.end());
  }
  Poly mu = byte_decode(m.data(), 1);
  for (auto& x : mu) x = static_cast<int16_t>(decompress(static_cast<uint16_t>(x), 1));
  Poly acc{};
  for (int j = 0; j < P.k; ++j) acc = poly_add(acc, poly_mul_ntt(that[static_cast<size_t>(j)], y[static_cast<size_t>(j)]));
  inv_ntt(acc.data());
  Poly v = poly_add(poly_add(acc, e2), mu);
  for (auto& x : v) x = static_cast<int16_t>(compress(static_cast<uint16_t>(x), P.dv));
  const Bytes enc = byte_encode(v, P.dv);
  c.insert(c.end(), enc.begin(), enc.end());
  return c;
}

Bytes kpke_decrypt(const Params& P, const uint8_t* dk_pke, const Bytes& c) {  // Algorithm 15
  const size_t c1len = static_cast<size_t>(32 * P.du * P.k);
  PolyVec up;
  up.reserve(static_cast<size_t>(P.k));
  for (int i = 0; i < P.k; ++i) {
    Poly u = byte_decode(c.data() + static_cast<size_t>(32 * P.du * i), P.du);
    for (auto& x : u) x = static_cast<int16_t>(decompress(static_cast<uint16_t>(x), P.du));
    ntt(u.data());
    up.push_back(u);
  }
  Poly v = byte_decode(c.data() + c1len, P.dv);
  for (auto& x : v) x = static_cast<int16_t>(decompress(static_cast<uint16_t>(x), P.dv));
  Poly acc{};
  for (int i = 0; i < P.k; ++i) acc = poly_add(acc, poly_mul_ntt(byte_decode(dk_pke + 384 * i, 12), up[static_cast<size_t>(i)]));
  inv_ntt(acc.data());
  Poly w = poly_sub(v, acc);
  for (auto& x : w) x = static_cast<int16_t>(compress(static_cast<uint16_t>(x), 1));
  return byte_encode(w, 1);
}

size_t ek_size(const Params& P) { return static_cast<size_t>(384 * P.k + 32); }
size_t dk_size(const Params& P) { return static_cast<size_t>(768 * P.k + 96); }
size_t ct_size(const Params& P) { return static_cast<size_t>(32 * (P.du * P.k + P.dv)); }

}  // namespace

// ------------------------------------------------------------------- public building blocks ---------------------
void ntt(int16_t f[256]) {  // Algorithm 9
  const Tables& T = tables();
  int i = 1;
  for (int len = 128; len >= 2; len >>= 1)
    for (int start = 0; start < kN; start += 2 * len) {
      const int zeta = T.zeta[static_cast<size_t>(i++)];
      for (int j = start; j < start + len; ++j) {
        const int t = mul_q(zeta, f[j + len]);
        f[j + len] = sub_q(f[j], t);
        f[j] = add_q(f[j], t);
      }
    }
}

void inv_ntt(int16_t f[256]) {  // Algorithm 10
  const Tables& T = tables();
  int i = 127;
  for (int len = 2; len <= 128; len <<= 1)
    for (int start = 0; start < kN; start += 2 * len) {
      const int zeta = T.zeta[static_cast<size_t>(i--)];
      for (int j = start; j < start + len; ++j) {
        const int t = f[j];
        f[j] = add_q(t, f[j + len]);
        f[j + len] = mul_q(zeta, sub_q(f[j + len], t));
      }
    }
  for (int j = 0; j < kN; ++j) f[j] = mul_q(f[j], 3303);  // 128^-1 mod q
}

void multiply_ntts(const int16_t f[256], const int16_t g[256], int16_t h[256]) {  // Algorithms 11/12
  const Tables& T = tables();
  for (int i = 0; i < 128; ++i) {
    const int a0 = f[2 * i], a1 = f[2 * i + 1], b0 = g[2 * i], b1 = g[2 * i + 1], gm = T.gamma[static_cast<size_t>(i)];
    h[2 * i] = add_q(mul_q(a0, b0), mul_q(mul_q(a1, b1), gm));
    h[2 * i + 1] = add_q(mul_q(a0, b1), mul_q(a1, b0));
  }
}

uint16_t compress(uint16_t x, int d) {
  return static_cast<uint16_t>((((static_cast<uint32_t>(x) << d) + kQ / 2) / kQ) & ((1u << d) - 1));
}
uint16_t decompress(uint16_t y, int d) {
  return static_cast<uint16_t>((static_cast<uint32_t>(y) * kQ + (1u << (d - 1))) >> d);
}

bool mlkem_ek_check(Algo algo, const Bytes& ek) {
  const Params P = params_for(algo);
  if (ek.size() != ek_size(P)) return false;
  for (int i = 0; i < P.k; ++i) {  // ByteEncode12(ByteDecode12(x)) must equal x
    const Bytes re = byte_encode(byte_decode(ek.data() + 384 * i, 12), 12);
    if (memcmp(re.data(), ek.data() + 384 * i, 384) != 0) return false;
  }
  return true;
}

MlKemKeyPair mlkem_keygen_internal(Algo algo, const Bytes& d, const Bytes& z) {
  const Params P = params_for(algo);
  if (d.size() != 32 || z.size() != 32) throw PqError(ExitCode::Usage, "d and z must be 32 bytes");
  MlKemKeyPair kp;
  Bytes dk_pke;
  kpke_keygen(P, d, kp.ek, dk_pke);
  const Bytes h = H(kp.ek);
  kp.dk = cat({&dk_pke, &kp.ek, &h, &z});
  return kp;
}

MlKemEncaps mlkem_encaps_internal(Algo algo, const Bytes& ek, const Bytes& m) {
  const Params P = params_for(algo);
  if (m.size() != 32) throw PqError(ExitCode::Usage, "m must be 32 bytes");
  if (!mlkem_ek_check(algo, ek)) throw PqError(ExitCode::BadKey, "encapsulation key failed the FIPS 203 modulus check");
  const Bytes hek = H(ek);
  const Bytes kr = G(cat({&m, &hek}));
  MlKemEncaps out;
  out.ss.assign(kr.begin(), kr.begin() + 32);
  const Bytes r(kr.begin() + 32, kr.end());
  out.ct = kpke_encrypt(P, ek, m, r);
  return out;
}

Bytes mlkem_decaps_internal(Algo algo, const Bytes& dk, const Bytes& ct) {
  const Params P = params_for(algo);
  if (dk.size() != dk_size(P)) throw PqError(ExitCode::BadKey, "decapsulation key has the wrong size");
  if (ct.size() != ct_size(P)) throw PqError(ExitCode::BadSignature, "ciphertext has the wrong size");
  const size_t k384 = static_cast<size_t>(384 * P.k);
  const Bytes ek_pke(dk.begin() + static_cast<ptrdiff_t>(k384), dk.begin() + static_cast<ptrdiff_t>(2 * k384 + 32));
  const Bytes h(dk.begin() + static_cast<ptrdiff_t>(2 * k384 + 32), dk.begin() + static_cast<ptrdiff_t>(2 * k384 + 64));
  const Bytes z(dk.begin() + static_cast<ptrdiff_t>(2 * k384 + 64), dk.end());
  const Bytes mp = kpke_decrypt(P, dk.data(), ct);
  const Bytes kr = G(cat({&mp, &h}));
  const Bytes Kp(kr.begin(), kr.begin() + 32), rp(kr.begin() + 32, kr.end());
  const Bytes Kbar = J(cat({&z, &ct}));
  const Bytes cp = kpke_encrypt(P, ek_pke, mp, rp);  // re-encryption (FO transform)
  // constant-time select: equal -> K', different -> K_bar (implicit rejection)
  uint8_t diff = 0;
  for (size_t i = 0; i < ct.size(); ++i) diff = static_cast<uint8_t>(diff | (ct[i] ^ cp[i]));
  const uint8_t mask = static_cast<uint8_t>(-static_cast<int>((static_cast<unsigned>(diff) + 255u) >> 8));  // 0xFF iff diff != 0
  Bytes K(32);
  for (size_t i = 0; i < 32; ++i) K[i] = static_cast<uint8_t>((Kp[i] & ~mask) | (Kbar[i] & mask));
  return K;
}

}  // namespace pq::formula
