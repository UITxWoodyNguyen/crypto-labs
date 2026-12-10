#include "sig/common.hpp"

#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>

#include <algorithm>
#include <cctype>

#include "cryptopp_headers.hpp"

namespace sig {

namespace {
std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}
}  // namespace

const char* exit_code_name(ExitCode c) {
  switch (c) {
    case ExitCode::Ok: return "OK";
    case ExitCode::VerifyFailed: return "VERIFY_FAILED";
    case ExitCode::Usage: return "USAGE";
    case ExitCode::Io: return "IO_ERROR";
    case ExitCode::BadKey: return "BAD_KEY";
    case ExitCode::AlgoMismatch: return "ALGO_MISMATCH";
    case ExitCode::Unsupported: return "UNSUPPORTED";
    case ExitCode::BadSignature: return "BAD_SIGNATURE";
    case ExitCode::HashPolicy: return "HASH_POLICY";
    case ExitCode::Internal: return "INTERNAL";
  }
  return "UNKNOWN";
}

std::string algo_name(Algo a) {
  switch (a) {
    case Algo::EcdsaP256: return "ecdsa-p256";
    case Algo::EcdsaP384: return "ecdsa-p384";
    case Algo::RsaPss3072: return "rsa-pss-3072";
  }
  return "?";
}

Algo parse_algo(const std::string& s) {
  const std::string v = lower(s);
  if (v == "ecdsa-p256") return Algo::EcdsaP256;
  if (v == "ecdsa-p384") return Algo::EcdsaP384;
  if (v == "rsa-pss-3072") return Algo::RsaPss3072;
  throw SigError(ExitCode::Unsupported,
                 "unknown algorithm identifier '" + s + "' (expected ecdsa-p256 | ecdsa-p384 | rsa-pss-3072)");
}

std::string hash_name(Hash h) { return h == Hash::Sha256 ? "sha256" : "sha384"; }

Hash parse_hash(const std::string& s) {
  const std::string v = lower(s);
  if (v == "sha256" || v == "sha-256") return Hash::Sha256;
  if (v == "sha384" || v == "sha-384") return Hash::Sha384;
  throw SigError(ExitCode::Unsupported, "unsupported hash '" + s + "' (expected sha256 | sha384)");
}

KeyFormat parse_key_format(const std::string& s) {
  const std::string v = lower(s);
  if (v == "auto") return KeyFormat::Auto;
  if (v == "pem") return KeyFormat::Pem;
  if (v == "der") return KeyFormat::Der;
  throw SigError(ExitCode::Unsupported, "unsupported key format '" + s + "' (expected pem | der | auto)");
}

SigEncoding parse_encoding(const std::string& s) {
  const std::string v = lower(s);
  if (v == "raw") return SigEncoding::Raw;
  if (v == "der") return SigEncoding::Der;
  if (v == "hex") return SigEncoding::Hex;
  if (v == "base64") return SigEncoding::Base64;
  throw SigError(ExitCode::Unsupported, "unsupported encoding '" + s + "' (expected raw | der | hex | base64)");
}

SigFormat parse_sig_format(const std::string& s) {
  const std::string v = lower(s);
  if (v == "raw" || v == "p1363") return SigFormat::P1363;
  if (v == "der") return SigFormat::Der;
  throw SigError(ExitCode::Unsupported, "unsupported signature format '" + s + "' (expected raw | der)");
}

bool is_ecdsa(Algo a) { return a == Algo::EcdsaP256 || a == Algo::EcdsaP384; }

std::size_t ecdsa_field_bytes(Algo a) { return a == Algo::EcdsaP256 ? 32 : 48; }

std::size_t raw_signature_size(Algo a) { return is_ecdsa(a) ? 2 * ecdsa_field_bytes(a) : kRsaModulusBytes; }

std::size_t hash_size(Hash h) { return h == Hash::Sha256 ? 32 : 48; }

void check_hash_policy(Algo a, Hash h) {
  if (a == Algo::EcdsaP256 && h != Hash::Sha256) {
    throw SigError(ExitCode::HashPolicy, "ecdsa-p256 only allows sha256 (got " + hash_name(h) + ")");
  }
}

Bytes digest(Hash h, const std::uint8_t* data, std::size_t len) {
  static const std::uint8_t zero = 0;
  const EVP_MD* md = (h == Hash::Sha256) ? EVP_sha256() : EVP_sha384();
  Bytes out(EVP_MAX_MD_SIZE);
  unsigned int n = 0;
  if (EVP_Digest(len ? data : &zero, len, out.data(), &n, md, nullptr) != 1) {
    ERR_clear_error();
    throw SigError(ExitCode::Internal, "digest computation failed");
  }
  out.resize(n);
  return out;
}

std::string openssl_version_string() { return OpenSSL_version(OPENSSL_VERSION); }

std::string cryptopp_version_string() {
  const int v = CRYPTOPP_VERSION;  // e.g. 860
  return std::to_string(v / 100) + "." + std::to_string((v / 10) % 10) + "." + std::to_string(v % 10);
}

}  // namespace sig
