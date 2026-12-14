#include "pq/common.hpp"

#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>

#include <algorithm>
#include <cctype>

using namespace std;

namespace pq {

namespace {
string lower(string s) {
  transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
  return s;
}

const vector<ParamInfo> kTable = {
    {Algo::MlDsa44, "mldsa-44", "ML-DSA-44", true, 2, "~128-bit", 1312, 2560, 2420, 0, 32},
    {Algo::MlDsa65, "mldsa-65", "ML-DSA-65", true, 3, "~192-bit", 1952, 4032, 3309, 0, 32},
    {Algo::MlDsa87, "mldsa-87", "ML-DSA-87", true, 5, "~256-bit", 2592, 4896, 4627, 0, 32},
    {Algo::MlKem512, "mlkem-512", "ML-KEM-512", false, 1, "~AES-128", 800, 1632, 768, 32, 64},
    {Algo::MlKem768, "mlkem-768", "ML-KEM-768", false, 3, "~AES-192", 1184, 2400, 1088, 32, 64},
    {Algo::MlKem1024, "mlkem-1024", "ML-KEM-1024", false, 5, "~AES-256", 1568, 3168, 1568, 32, 64},
};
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
    case ExitCode::BadContext: return "BAD_CONTEXT";
    case ExitCode::Internal: return "INTERNAL";
    case ExitCode::CertInvalid: return "CERT_INVALID";
  }
  return "UNKNOWN";
}

const ParamInfo& info(Algo a) { return kTable[static_cast<size_t>(a)]; }

const vector<Algo>& all_algos() {
  static const vector<Algo> v = {Algo::MlDsa44, Algo::MlDsa65, Algo::MlDsa87, Algo::MlKem512, Algo::MlKem768, Algo::MlKem1024};
  return v;
}

string algo_name(Algo a) { return info(a).cli_name; }

Algo parse_algo(const string& s) {
  const string v = lower(s);
  for (const ParamInfo& p : kTable)
    if (v == p.cli_name || v == lower(p.openssl_name)) return p.algo;
  throw PqError(ExitCode::Unsupported,
                "unknown algorithm identifier '" + s + "' (expected mldsa-44|65|87 or mlkem-512|768|1024)");
}

KeyFormat parse_key_format(const string& s) {
  const string v = lower(s);
  if (v == "auto") return KeyFormat::Auto;
  if (v == "pem") return KeyFormat::Pem;
  if (v == "der") return KeyFormat::Der;
  throw PqError(ExitCode::Unsupported, "unsupported key format '" + s + "' (expected pem | der | auto)");
}

Encoding parse_encoding(const string& s) {
  const string v = lower(s);
  if (v == "raw") return Encoding::Raw;
  if (v == "hex") return Encoding::Hex;
  if (v == "base64") return Encoding::Base64;
  throw PqError(ExitCode::Unsupported, "unsupported encoding '" + s + "' (expected raw | hex | base64)");
}

bool ct_equal(const Bytes& a, const Bytes& b) {
  if (a.size() != b.size()) return false;
  return CRYPTO_memcmp(a.data(), b.data(), a.size()) == 0;
}

string openssl_version_string() { return OpenSSL_version(OPENSSL_VERSION); }

void require_pq_support() {
  EVP_KEYMGMT* km = EVP_KEYMGMT_fetch(nullptr, "ML-DSA-44", nullptr);
  EVP_KEYMGMT* kk = EVP_KEYMGMT_fetch(nullptr, "ML-KEM-512", nullptr);
  const bool ok = km != nullptr && kk != nullptr;
  EVP_KEYMGMT_free(km);
  EVP_KEYMGMT_free(kk);
  ERR_clear_error();
  if (!ok)
    throw PqError(ExitCode::Unsupported, "the linked OpenSSL (" + openssl_version_string() +
                                             ") has no ML-DSA/ML-KEM; OpenSSL >= 3.5 is required (see README)");
}

}  // namespace pq
