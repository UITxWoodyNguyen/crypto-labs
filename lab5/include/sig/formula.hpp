// BONUS (+15): formula-level implementations built from primitives (Crypto++ Integer + SHA/HMAC only).
//   * P-256 affine point arithmetic (add / double / double-and-add), modular inversion (extended Euclid)
//   * ECDSA-P256/SHA-256 with RFC 6979 nonces
//   * RSA modular exponentiation (square-and-multiply) and EMSA-PSS encode/verify (RFC 8017 s9.1)
// EDUCATIONAL ONLY: variable-time, no blinding, no CRT. Never use for real keys (see README, side-channels).
#pragma once
#include "sig/common.hpp"
#include "sig/keys.hpp"

namespace sig::formula {

// Sanity checks of the hard-coded P-256 constants (G on curve, n*G = infinity). Throws on failure.
void self_check_p256();

Bytes ecdsa_p256_sha256_sign(const Bytes& scalar32, const Bytes& msg);                       // returns r||s
bool ecdsa_p256_sha256_verify(const Bytes& pub_uncompressed, const Bytes& msg, const Bytes& raw_sig);

// RSA-PSS-3072 / SHA-256 / salt 32. Key material is read from an OpenSSL key (n, e, d).
Bytes rsa_pss_sha256_sign(const PKey& priv, const Bytes& msg);
bool rsa_pss_sha256_verify(const PKey& pub, const Bytes& msg, const Bytes& sig);

// Exposed for tests / report figures.
Bytes emsa_pss_encode_sha256(const Bytes& msg, std::size_t em_bits, const Bytes& salt);
bool emsa_pss_verify_sha256(const Bytes& msg, const Bytes& em, std::size_t em_bits, std::size_t salt_len);

}  // namespace sig::formula
