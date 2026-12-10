// Key generation, PEM/DER (de)serialisation and strict validation (OpenSSL EVP).
// Private keys:  PKCS#8 (PEM label "PRIVATE KEY").  Public keys: X.509 SubjectPublicKeyInfo ("PUBLIC KEY").
#pragma once
#include <openssl/evp.h>

#include <memory>
#include <string>

#include "sig/common.hpp"

namespace sig {

struct EvpKeyDeleter {
  void operator()(EVP_PKEY* p) const { EVP_PKEY_free(p); }
};
using PKey = std::unique_ptr<EVP_PKEY, EvpKeyDeleter>;

PKey generate_key(Algo algo);

Bytes encode_private_key(const PKey& key, KeyFormat fmt);  // fmt: Pem | Der (Auto -> Pem)
Bytes encode_public_key(const PKey& key, KeyFormat fmt);

// Parse + validate. `fmt == Auto` detects PEM by its "-----BEGIN" armour. Fail closed:
//   BadKey        malformed / truncated / corrupted / encrypted / weak (RSA < 3072 bits, e < 65537)
//   AlgoMismatch  well-formed key of a different type or curve than `algo`
PKey load_private_key(const Bytes& data, KeyFormat fmt, Algo algo);
PKey load_public_key(const Bytes& data, KeyFormat fmt, Algo algo);

// SHA-256 over the SubjectPublicKeyInfo DER (hex) - convenient key fingerprint.
std::string public_key_fingerprint(const PKey& key);

// Raw material needed by the Crypto++ ECDSA back end (fixed-width, big-endian).
Bytes ec_private_scalar(const PKey& key, Algo algo);
Bytes ec_public_point_uncompressed(const PKey& key);  // 0x04 || X || Y

}  // namespace sig
