// Lab 6 - Post-quantum signatures (ML-DSA, FIPS 204) and KEMs (ML-KEM, FIPS 203).
// Common types, parameter tables and error codes.
#pragma once
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace pq {

using namespace std;

using Bytes = vector<uint8_t>;

enum class Algo { MlDsa44, MlDsa65, MlDsa87, MlKem512, MlKem768, MlKem1024 };
enum class KeyFormat { Auto, Pem, Der };
enum class Encoding { Default, Raw, Hex, Base64 };

enum class ExitCode : int {
  Ok = 0,
  VerifyFailed = 1,   // signature invalid / shared secret mismatch / certificate signature invalid
  Usage = 2,
  Io = 3,
  BadKey = 4,         // malformed / corrupted / wrong-size key
  AlgoMismatch = 5,   // key belongs to a different parameter set or to a KEM instead of a signature scheme
  Unsupported = 6,
  BadSignature = 7,   // wrong signature / ciphertext length or malformed text encoding
  BadContext = 8,     // ML-DSA context string longer than 255 bytes
  Internal = 9,
  CertInvalid = 10    // malformed certificate, unknown field, issuer mismatch, outside validity period
};

class PqError : public runtime_error {
 public:
  PqError(ExitCode c, const string& m) : runtime_error(m), code_(c) {}
  ExitCode code() const noexcept { return code_; }

 private:
  ExitCode code_;
};

const char* exit_code_name(ExitCode c);

// Static description of one parameter set (sizes from FIPS 203 Table 3 / FIPS 204 Table 2).
struct ParamInfo {
  Algo algo;
  const char* cli_name;      // mldsa-44 ...
  const char* openssl_name;  // ML-DSA-44 ...
  bool is_signature;
  int nist_level;            // 1/2/3/5 (ML-KEM-512 = level 1, ML-DSA-44 = level 2)
  const char* classical_eq;  // rough classical-security equivalent
  size_t public_key;         // pk / ek bytes
  size_t secret_key;         // expanded sk / dk bytes
  size_t output;             // signature / ciphertext bytes
  size_t shared_secret;      // 0 for signatures, 32 for ML-KEM
  size_t seed;               // keygen seed bytes (32 ML-DSA, 64 ML-KEM)
};

const ParamInfo& info(Algo a);
const vector<Algo>& all_algos();
Algo parse_algo(const string& s);
inline bool is_signature(Algo a) { return info(a).is_signature; }
inline bool is_kem(Algo a) { return !info(a).is_signature; }
string algo_name(Algo a);

KeyFormat parse_key_format(const string& s);
Encoding parse_encoding(const string& s);

constexpr size_t kMaxContextBytes = 255;
constexpr size_t kMlKemSharedSecretBytes = 32;

// Constant-time equality for secrets of equal length (false if lengths differ).
bool ct_equal(const Bytes& a, const Bytes& b);

string openssl_version_string();
// Throws PqError(Unsupported) when the linked OpenSSL has no ML-DSA / ML-KEM (needs >= 3.5).
void require_pq_support();

}  // namespace pq
