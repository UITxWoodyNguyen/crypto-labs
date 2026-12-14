// BONUS (+15) A: formula-level ML-KEM (FIPS 203) written from primitives.
//   * NTT / inverse NTT over Z_3329 (zeta = 17), base-case multiplication
//   * SampleNTT (rejection sampling from SHAKE128), SamplePolyCBD (SHAKE256 PRF)
//   * Compress / Decompress, ByteEncode / ByteDecode, K-PKE, FO transform with implicit rejection
// Only SHA3-256/512 and SHAKE128/256 come from OpenSSL. Cross-checked bit-for-bit against OpenSSL's ML-KEM in the tests.
// Constant-time notes: no secret-dependent branches or indices in NTT / decaps; the ciphertext comparison and the
// K / K_bar selection use masks. Educational code - not audited, not for real keys.
#pragma once
#include "pq/common.hpp"

namespace pq::formula {

using namespace std;

struct MlKemKeyPair {
  Bytes ek;  // encapsulation key  (384k + 32 bytes)
  Bytes dk;  // decapsulation key  (768k + 96 bytes) = dk_pke || ek || H(ek) || z
};
struct MlKemEncaps {
  Bytes ct;
  Bytes ss;
};

MlKemKeyPair mlkem_keygen_internal(Algo algo, const Bytes& d, const Bytes& z);        // ML-KEM.KeyGen_internal (Alg. 16)
MlKemEncaps mlkem_encaps_internal(Algo algo, const Bytes& ek, const Bytes& m);        // ML-KEM.Encaps_internal (Alg. 17)
Bytes mlkem_decaps_internal(Algo algo, const Bytes& dk, const Bytes& ct);             // ML-KEM.Decaps_internal (Alg. 18)
bool mlkem_ek_check(Algo algo, const Bytes& ek);                                      // FIPS 203 s7.2 modulus check

// Building blocks exposed for unit tests / the report.
void ntt(int16_t f[256]);
void inv_ntt(int16_t f[256]);
void multiply_ntts(const int16_t f[256], const int16_t g[256], int16_t h[256]);
uint16_t compress(uint16_t x, int d);
uint16_t decompress(uint16_t y, int d);

}  // namespace pq::formula
