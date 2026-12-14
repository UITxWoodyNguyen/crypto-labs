// ML-KEM (FIPS 203) encapsulation / decapsulation.
#pragma once
#include "pq/common.hpp"
#include "pq/keys.hpp"

namespace pq {

using namespace std;

struct EncapsResult {
  Bytes ciphertext;
  Bytes shared_secret;  // 32 bytes
};

// `ikme` (32 bytes) = deterministic encapsulation randomness m, for KATs/tests only. Normal use: nullptr (CSPRNG).
EncapsResult kem_encapsulate(const PKey& pub, Algo algo, const Bytes* ikme = nullptr);

// ML-KEM uses IMPLICIT REJECTION (Fujisaki-Okamoto): a modified ciphertext of the right length does NOT raise an
// error - it yields a pseudorandom secret unrelated to the real one. Only a wrong ciphertext LENGTH throws
// PqError(BadSignature). Callers detect tampering by the key-confirmation / MAC that follows in a protocol.
Bytes kem_decapsulate(const PKey& priv, Algo algo, const Bytes& ciphertext);

}  // namespace pq
