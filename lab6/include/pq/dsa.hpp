// ML-DSA (FIPS 204) detached signatures, "pure" mode with optional context string.
#pragma once
#include "pq/common.hpp"
#include "pq/keys.hpp"

namespace pq {

using namespace std;

struct SignOptions {
  Bytes context;               // 0..255 bytes, domain separation (verifier must use the same)
  bool deterministic = false;  // false = hedged (fresh 32-byte rnd, FIPS 204 default); true = rnd = 0^32
};

// Signature size is fixed by the parameter set (2420 / 3309 / 4627 bytes).
Bytes dsa_sign(const PKey& priv, Algo algo, const uint8_t* msg, size_t len, const SignOptions& opt = {});
inline Bytes dsa_sign(const PKey& priv, Algo algo, const Bytes& m, const SignOptions& opt = {}) {
  return dsa_sign(priv, algo, m.data(), m.size(), opt);
}

// true = valid, false = well-formed but invalid. Throws PqError(BadSignature) on wrong signature length,
// PqError(BadContext) on a context longer than 255 bytes.
bool dsa_verify(const PKey& pub, Algo algo, const uint8_t* msg, size_t len, const Bytes& sig, const Bytes& context = {});
inline bool dsa_verify(const PKey& pub, Algo algo, const Bytes& m, const Bytes& sig, const Bytes& context = {}) {
  return dsa_verify(pub, algo, m.data(), m.size(), sig, context);
}

}  // namespace pq
