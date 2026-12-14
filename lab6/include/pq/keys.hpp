// ML-DSA / ML-KEM key handling on top of OpenSSL >= 3.5 EVP.
// Private keys: PKCS#8 ("PRIVATE KEY"), public keys: SubjectPublicKeyInfo ("PUBLIC KEY"), PEM or DER.
#pragma once
#include <openssl/evp.h>

#include <memory>
#include <string>

#include "pq/common.hpp"

namespace pq {

using namespace std;

struct EvpKeyDeleter {
  void operator()(EVP_PKEY* p) const { EVP_PKEY_free(p); }
};
using PKey = unique_ptr<EVP_PKEY, EvpKeyDeleter>;

PKey generate_key(Algo algo);                                  // system CSPRNG
// TEST/KAT ONLY (never exposed on the CLI): deterministic key from a seed (32 B ML-DSA, 64 B ML-KEM = d||z).
PKey generate_key_from_seed(Algo algo, const Bytes& seed);
// Import a raw FIPS-encoded public key (pk / ek); validates length (and, via OpenSSL, the ML-KEM modulus check).
PKey import_public_raw(Algo algo, const Bytes& raw);

Bytes encode_private_key(const PKey& key, KeyFormat fmt);      // Auto -> PEM
Bytes encode_public_key(const PKey& key, KeyFormat fmt);

// Strict parsing. BadKey = malformed/corrupted/truncated/encrypted/wrong size; AlgoMismatch = other parameter set or kind.
PKey load_private_key(const Bytes& data, KeyFormat fmt, Algo algo);
PKey load_public_key(const Bytes& data, KeyFormat fmt, Algo algo);

Bytes raw_public_key(const PKey& key);   // pk / ek
Bytes raw_private_key(const PKey& key);  // expanded sk / dk (secret!)
string public_key_fingerprint(const PKey& key);  // SHA-256 of the SPKI DER (hex)

}  // namespace pq
