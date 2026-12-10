#include "sig/formula.hpp"

#include <openssl/bn.h>
#include <openssl/core_names.h>

#include <algorithm>
#include <cstddef>

#include "cryptopp_headers.hpp"

namespace sig::formula {

using CryptoPP::Integer;

namespace {

// ----------------------------------------------------------------- helpers -------------------
Integer to_int(const Bytes& b) { return b.empty() ? Integer::Zero() : Integer(b.data(), b.size()); }

Bytes to_bytes(const Integer& v, std::size_t len) {
  Bytes out(len);
  v.Encode(out.data(), len);  // big-endian, zero-padded; asserts when v does not fit
  return out;
}

Integer from_bn(EVP_PKEY* k, const char* name) {
  BIGNUM* raw = nullptr;
  if (EVP_PKEY_get_bn_param(k, name, &raw) != 1) throw SigError(ExitCode::BadKey, "cannot read RSA parameter");
  Bytes b(static_cast<std::size_t>(BN_num_bytes(raw)));
  BN_bn2bin(raw, b.data());
  BN_clear_free(raw);
  return to_int(b);
}

// Extended Euclid: returns a^-1 mod m (m > 1, gcd(a, m) = 1).
Integer mod_inverse(const Integer& a, const Integer& m) {
  Integer r0 = m, r1 = a % m, t0 = Integer::Zero(), t1 = Integer::One();
  while (!r1.IsZero()) {
    const Integer q = r0 / r1;
    Integer r2 = r0 - q * r1;
    Integer t2 = t0 - q * t1;
    r0 = r1; r1 = r2; t0 = t1; t1 = t2;
  }
  if (r0 != Integer::One()) throw SigError(ExitCode::Internal, "modular inverse does not exist");
  return t0.IsNegative() ? t0 + m : t0;
}

// Left-to-right square-and-multiply. Branches on every exponent bit => NOT constant time.
Integer mod_exp(const Integer& base, const Integer& e, const Integer& m) {
  Integer r = Integer::One();
  for (int i = static_cast<int>(e.BitCount()) - 1; i >= 0; --i) {
    r = (r * r) % m;
    if (e.GetBit(static_cast<std::size_t>(i))) r = (r * base) % m;
  }
  return r;
}

// ----------------------------------------------------------------- P-256 ---------------------
struct Pt {
  Integer x, y;
  bool inf = true;
};

struct Curve {
  Integer p, a, b, n;
  Pt g;
};

const Curve& p256() {
  static const Curve c = [] {
    Curve k;
    k.p = Integer("FFFFFFFF00000001000000000000000000000000FFFFFFFFFFFFFFFFFFFFFFFFh");
    k.a = k.p - Integer(3);
    k.b = Integer("5AC635D8AA3A93E7B3EBBD55769886BC651D06B0CC53B0F63BCE3C3E27D2604Bh");
    k.n = Integer("FFFFFFFF00000000FFFFFFFFFFFFFFFFBCE6FAADA7179E84F3B9CAC2FC632551h");
    k.g.x = Integer("6B17D1F2E12C4247F8BCE6E563A440F277037D812DEB33A0F4A13945D898C296h");
    k.g.y = Integer("4FE342E2FE1A7F9B8EE7EB4A7C0F9E162BCE33576B315ECECBB6406837BF51F5h");
    k.g.inf = false;
    return k;
  }();
  return c;
}

Integer modp(const Integer& v, const Integer& p) {
  Integer r = v % p;
  return r.IsNegative() ? r + p : r;
}

bool on_curve(const Curve& c, const Pt& P) {
  if (P.inf) return true;
  const Integer lhs = modp(P.y * P.y, c.p);
  const Integer rhs = modp(P.x * P.x * P.x + c.a * P.x + c.b, c.p);
  return lhs == rhs;
}

Pt pt_add(const Curve& c, const Pt& P, const Pt& Q) {
  if (P.inf) return Q;
  if (Q.inf) return P;
  Integer lambda;
  if (P.x == Q.x) {
    if (modp(P.y + Q.y, c.p).IsZero()) return Pt{};  // P + (-P) = O
    lambda = modp((Integer(3) * P.x * P.x + c.a) * mod_inverse(Integer(2) * P.y, c.p), c.p);  // doubling
  } else {
    lambda = modp((Q.y - P.y) * mod_inverse(modp(Q.x - P.x, c.p), c.p), c.p);
  }
  Pt R;
  R.inf = false;
  R.x = modp(lambda * lambda - P.x - Q.x, c.p);
  R.y = modp(lambda * (P.x - R.x) - P.y, c.p);
  return R;
}

Pt pt_mul(const Curve& c, const Integer& k, const Pt& P) {
  Pt R;  // infinity
  for (int i = static_cast<int>(k.BitCount()) - 1; i >= 0; --i) {
    R = pt_add(c, R, R);
    if (k.GetBit(static_cast<std::size_t>(i))) R = pt_add(c, R, P);
  }
  return R;
}

// RFC 6979 section 3.2 for qlen = hlen = 256 (P-256 + SHA-256): HMAC_DRBG with retry predicate.
template <class Fn>
void rfc6979_try_k(const Integer& x, const Bytes& h1, Fn&& accept) {
  const Curve& c = p256();
  const Bytes xo = to_bytes(x, 32);
  const Bytes ho = to_bytes(to_int(h1) % c.n, 32);  // bits2octets
  Bytes V(32, 0x01), K(32, 0x00);
  auto hmac = [](const Bytes& key, const Bytes& data) {
    CryptoPP::HMAC<CryptoPP::SHA256> h(key.data(), key.size());
    h.Update(data.data(), data.size());
    Bytes out(32);
    h.Final(out.data());
    return out;
  };
  auto cat = [](const Bytes& v, std::uint8_t sep, const Bytes* a, const Bytes* b) {
    Bytes r;
    r.reserve(v.size() + (sep != 0xFF ? 1u : 0u) + (a ? a->size() : 0u) + (b ? b->size() : 0u));
    r.insert(r.end(), v.begin(), v.end());
    if (sep != 0xFF) r.push_back(sep);
    if (a) r.insert(r.end(), a->begin(), a->end());
    if (b) r.insert(r.end(), b->begin(), b->end());
    return r;
  };
  K = hmac(K, cat(V, 0x00, &xo, &ho)); V = hmac(K, V);
  K = hmac(K, cat(V, 0x01, &xo, &ho)); V = hmac(K, V);
  for (;;) {
    V = hmac(K, V);
    const Integer k = to_int(V);
    if (k >= Integer::One() && k < c.n && accept(k)) return;
    K = hmac(K, cat(V, 0x00, nullptr, nullptr)); V = hmac(K, V);
  }
}

Bytes sha256(const Bytes& d) { return digest(Hash::Sha256, d); }

// ----------------------------------------------------------------- MGF1 / PSS -----------------
Bytes mgf1_sha256(const Bytes& seed, std::size_t len) {
  Bytes out;
  for (std::uint32_t ctr = 0; out.size() < len; ++ctr) {
    Bytes in = seed;
    in.push_back(static_cast<std::uint8_t>(ctr >> 24));
    in.push_back(static_cast<std::uint8_t>(ctr >> 16));
    in.push_back(static_cast<std::uint8_t>(ctr >> 8));
    in.push_back(static_cast<std::uint8_t>(ctr));
    const Bytes h = sha256(in);
    out.insert(out.end(), h.begin(), h.end());
  }
  out.resize(len);
  return out;
}

}  // namespace

void self_check_p256() {
  const Curve& c = p256();
  if (!on_curve(c, c.g)) throw SigError(ExitCode::Internal, "P-256 generator is not on the curve (bad constants)");
  if (!pt_mul(c, c.n, c.g).inf) throw SigError(ExitCode::Internal, "n*G != infinity (bad constants)");
}

// ----------------------------------------------------------------- ECDSA ----------------------
Bytes ecdsa_p256_sha256_sign(const Bytes& scalar32, const Bytes& msg) {
  const Curve& c = p256();
  const Integer x = to_int(scalar32);
  if (x.IsZero() || x >= c.n) throw SigError(ExitCode::BadKey, "private scalar out of range");
  const Bytes h = sha256(msg);
  const Integer e = to_int(h);  // hlen == qlen, so no truncation
  Integer r, s;
  rfc6979_try_k(x, h, [&](const Integer& k) {
    const Pt R = pt_mul(c, k, c.g);
    r = R.x % c.n;
    if (r.IsZero()) return false;
    s = (mod_inverse(k, c.n) * ((e + r * x) % c.n)) % c.n;
    return !s.IsZero();
  });
  Bytes out = to_bytes(r, 32);
  const Bytes sb = to_bytes(s, 32);
  out.insert(out.end(), sb.begin(), sb.end());
  return out;
}

bool ecdsa_p256_sha256_verify(const Bytes& pub, const Bytes& msg, const Bytes& sig) {
  const Curve& c = p256();
  if (sig.size() != 64) throw SigError(ExitCode::BadSignature, "ECDSA-P256 signature must be 64 bytes");
  if (pub.size() != 65 || pub[0] != 0x04) throw SigError(ExitCode::BadKey, "expected uncompressed P-256 point");
  Pt Q;
  Q.inf = false;
  Q.x = to_int(Bytes(pub.begin() + 1, pub.begin() + 33));
  Q.y = to_int(Bytes(pub.begin() + 33, pub.end()));
  if (Q.x >= c.p || Q.y >= c.p || !on_curve(c, Q)) throw SigError(ExitCode::BadKey, "public point not on curve");
  const Integer r = to_int(Bytes(sig.begin(), sig.begin() + 32));
  const Integer s = to_int(Bytes(sig.begin() + 32, sig.end()));
  if (r.IsZero() || s.IsZero() || r >= c.n || s >= c.n) return false;
  const Integer e = to_int(sha256(msg));
  const Integer w = mod_inverse(s, c.n);
  const Integer u1 = (e * w) % c.n, u2 = (r * w) % c.n;
  const Pt P = pt_add(c, pt_mul(c, u1, c.g), pt_mul(c, u2, Q));
  return !P.inf && (P.x % c.n) == r;
}

// ----------------------------------------------------------------- RSA-PSS --------------------
Bytes emsa_pss_encode_sha256(const Bytes& msg, std::size_t em_bits, const Bytes& salt) {
  const std::size_t hlen = 32, em_len = (em_bits + 7) / 8;
  if (em_len < hlen + salt.size() + 2) throw SigError(ExitCode::Internal, "encoding error: modulus too short");
  const Bytes mhash = sha256(msg);
  Bytes mprime(8, 0x00);
  mprime.insert(mprime.end(), mhash.begin(), mhash.end());
  mprime.insert(mprime.end(), salt.begin(), salt.end());
  const Bytes H = sha256(mprime);
  Bytes db(em_len - hlen - 1, 0x00);                  // PS
  db[em_len - hlen - salt.size() - 2] = 0x01;         // 0x01 separator
  std::copy(salt.begin(), salt.end(), db.end() - static_cast<std::ptrdiff_t>(salt.size()));
  const Bytes mask = mgf1_sha256(H, db.size());
  for (std::size_t i = 0; i < db.size(); ++i) db[i] ^= mask[i];
  db[0] &= static_cast<std::uint8_t>(0xFF >> (8 * em_len - em_bits));  // clear leftmost bits
  Bytes em = db;
  em.insert(em.end(), H.begin(), H.end());
  em.push_back(0xBC);
  return em;
}

bool emsa_pss_verify_sha256(const Bytes& msg, const Bytes& em, std::size_t em_bits, std::size_t salt_len) {
  const std::size_t hlen = 32, em_len = (em_bits + 7) / 8;
  if (em.size() != em_len || em_len < hlen + salt_len + 2 || em.back() != 0xBC) return false;
  const std::size_t db_len = em_len - hlen - 1;
  Bytes db(em.begin(), em.begin() + static_cast<std::ptrdiff_t>(db_len));
  const Bytes H(em.begin() + static_cast<std::ptrdiff_t>(db_len), em.end() - 1);
  const std::uint8_t top_mask = static_cast<std::uint8_t>(0xFF << (8 - (8 * em_len - em_bits)));
  if ((8 * em_len - em_bits) > 0 && (db[0] & top_mask) != 0) return false;
  const Bytes mask = mgf1_sha256(H, db_len);
  for (std::size_t i = 0; i < db_len; ++i) db[i] ^= mask[i];
  db[0] &= static_cast<std::uint8_t>(0xFF >> (8 * em_len - em_bits));
  const std::size_t sep = db_len - salt_len - 1;  // salt length is fixed by policy (= hLen)
  for (std::size_t i = 0; i < sep; ++i)
    if (db[i] != 0x00) return false;
  if (db[sep] != 0x01) return false;
  const Bytes salt(db.begin() + static_cast<std::ptrdiff_t>(sep) + 1, db.end());
  Bytes mprime(8, 0x00);
  const Bytes mhash = sha256(msg);
  mprime.insert(mprime.end(), mhash.begin(), mhash.end());
  mprime.insert(mprime.end(), salt.begin(), salt.end());
  return sha256(mprime) == H;
}

Bytes rsa_pss_sha256_sign(const PKey& priv, const Bytes& msg) {
  const Integer n = from_bn(priv.get(), OSSL_PKEY_PARAM_RSA_N), d = from_bn(priv.get(), OSSL_PKEY_PARAM_RSA_D);
  const std::size_t mod_bits = n.BitCount(), k = (mod_bits + 7) / 8;
  CryptoPP::AutoSeededRandomPool rng;  // fresh random salt per signature
  Bytes salt(32);
  rng.GenerateBlock(salt.data(), salt.size());
  const Bytes em = emsa_pss_encode_sha256(msg, mod_bits - 1, salt);
  const Integer m = to_int(em);
  if (m >= n) throw SigError(ExitCode::Internal, "message representative out of range");
  return to_bytes(mod_exp(m, d, n), k);  // s = m^d mod n
}

bool rsa_pss_sha256_verify(const PKey& pub, const Bytes& msg, const Bytes& sig) {
  const Integer n = from_bn(pub.get(), OSSL_PKEY_PARAM_RSA_N), e = from_bn(pub.get(), OSSL_PKEY_PARAM_RSA_E);
  const std::size_t mod_bits = n.BitCount(), k = (mod_bits + 7) / 8;
  if (sig.size() != k) throw SigError(ExitCode::BadSignature, "signature length != modulus length");
  const Integer s = to_int(sig);
  if (s >= n) return false;
  const Integer m = mod_exp(s, e, n);
  const std::size_t em_len = (mod_bits - 1 + 7) / 8;
  if (m.ByteCount() > em_len) return false;
  return emsa_pss_verify_sha256(msg, to_bytes(m, em_len), mod_bits - 1, 32);
}

}  // namespace sig::formula
