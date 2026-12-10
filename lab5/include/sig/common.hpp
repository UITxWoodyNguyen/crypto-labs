// Lab 5 - Classical digital signatures (ECDSA, RSA-PSS)
// Common types, error codes and small helpers shared by every module.
#pragma once
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace sig {

using Bytes = std::vector<std::uint8_t>;

enum class Algo { EcdsaP256, EcdsaP384, RsaPss3072 };
enum class Hash { Sha256, Sha384 };
enum class KeyFormat { Auto, Pem, Der };
// Signature wire encodings. Default = "not specified by the user" (CLI resolves it).
enum class SigEncoding { Default, Raw, Der, Hex, Base64 };
// Internal layout of an ECDSA signature when it is text-encoded (hex/base64).
enum class SigFormat { P1363, Der };

// Stable, documented process exit codes (also used as KAT "expect": "error:<NAME>").
enum class ExitCode : int {
  Ok = 0,            // success / signature valid
  VerifyFailed = 1,  // well-formed input, signature does NOT verify
  Usage = 2,         // bad command line
  Io = 3,            // file could not be read / written
  BadKey = 4,        // malformed, truncated, corrupted or weak key
  AlgoMismatch = 5,  // key type/curve does not match --algo
  Unsupported = 6,   // unsupported algorithm / encoding / format
  BadSignature = 7,  // malformed signature encoding or length
  HashPolicy = 8,    // hash function not allowed for this algorithm
  Internal = 9       // unexpected library failure
};

class SigError : public std::runtime_error {
 public:
  SigError(ExitCode c, const std::string& m) : std::runtime_error(m), code_(c) {}
  ExitCode code() const noexcept { return code_; }

 private:
  ExitCode code_;
};

const char* exit_code_name(ExitCode c);

// Identifier <-> enum (case-insensitive). Throw SigError(Unsupported) on unknown input.
std::string algo_name(Algo a);
Algo parse_algo(const std::string& s);
std::string hash_name(Hash h);
Hash parse_hash(const std::string& s);
KeyFormat parse_key_format(const std::string& s);
SigEncoding parse_encoding(const std::string& s);
SigFormat parse_sig_format(const std::string& s);

// Fixed parameters of the three schemes.
bool is_ecdsa(Algo a);
std::size_t ecdsa_field_bytes(Algo a);  // 32 (P-256) / 48 (P-384)
std::size_t raw_signature_size(Algo a); // ECDSA: r||s (2*field), RSA: 384 bytes
std::size_t hash_size(Hash h);          // 32 / 48
constexpr std::size_t kRsaModulusBits = 3072;
constexpr std::size_t kRsaModulusBytes = kRsaModulusBits / 8;

// Policy: SHA-256 for everything, SHA-384 additionally allowed for P-384 and RSA-PSS.
// Throws SigError(HashPolicy) when the combination is not allowed.
void check_hash_policy(Algo a, Hash h);

// One-shot digest through OpenSSL EVP (used for key fingerprints and the hash baseline).
Bytes digest(Hash h, const std::uint8_t* data, std::size_t len);
inline Bytes digest(Hash h, const Bytes& d) { return digest(h, d.data(), d.size()); }

// Build/runtime library versions for --verbose and the benchmark metadata.
std::string openssl_version_string();
std::string cryptopp_version_string();

}  // namespace sig
