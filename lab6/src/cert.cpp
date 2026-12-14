#include "pq/cert.hpp"

#include <openssl/rand.h>

#include <set>

#include "pq/dsa.hpp"
#include "pq/encoding.hpp"

using namespace std;

namespace pq {

namespace {
const set<string> kTbsFields = {"version", "serial", "subject", "issuer", "not_before", "not_after",
                                "public_key_algo", "public_key", "signature_algo"};

[[noreturn]] void bad(const string& m) { throw PqError(ExitCode::CertInvalid, "certificate: " + m); }

string req_str(const Json& c, const char* k) {
  if (!c.contains(k) || !c[k].is_string()) bad(string("field '") + k + "' missing or not a string");
  return c[k].get<string>();
}
int64_t req_int(const Json& c, const char* k) {
  if (!c.contains(k) || !c[k].is_number_integer()) bad(string("field '") + k + "' missing or not an integer");
  return c[k].get<int64_t>();
}

Json tbs_object(const Json& c) {
  Json t = Json::object();
  for (const string& k : kTbsFields) t[k] = c.at(k);
  return t;
}
Bytes cert_context() { return Bytes(kCertContext, kCertContext + char_traits<char>::length(kCertContext)); }
}  // namespace

string canonical_tbs(const Json& cert) { return tbs_object(cert).dump(); }  // sorted keys (via set), no whitespace

Json issue_certificate(const CertIssueRequest& r) {
  if (!r.ca_priv || !r.subject_pub) throw PqError(ExitCode::Usage, "CA private key and subject public key are required");
  if (!is_signature(r.ca_algo))
    throw PqError(ExitCode::Unsupported, "a CA key must be ML-DSA: ML-KEM can only encapsulate, it cannot sign");
  if (r.subject.empty() || r.issuer.empty()) throw PqError(ExitCode::Usage, "subject and issuer must not be empty");
  if (r.not_after <= r.not_before) throw PqError(ExitCode::Usage, "validity period is empty");
  Json c = Json::object();
  Bytes serial(16);
  if (RAND_bytes(serial.data(), static_cast<int>(serial.size())) != 1) throw PqError(ExitCode::Internal, "RAND_bytes failed");  // 128-bit serial
  c["version"] = 1;
  c["serial"] = to_hex(serial);
  c["subject"] = r.subject;
  c["issuer"] = r.issuer;
  c["not_before"] = r.not_before;
  c["not_after"] = r.not_after;
  c["public_key_algo"] = algo_name(r.subject_algo);
  c["public_key"] = to_base64(encode_public_key(*r.subject_pub, KeyFormat::Der));
  c["signature_algo"] = algo_name(r.ca_algo);
  SignOptions so;
  so.context = cert_context();
  so.deterministic = r.deterministic;
  const string tbs = canonical_tbs(c);
  c["signature"] = to_base64(dsa_sign(*r.ca_priv, r.ca_algo, reinterpret_cast<const uint8_t*>(tbs.data()), tbs.size(), so));
  return c;
}

CertCheck verify_certificate(const Json& c, const PKey& ca_pub, Algo ca_algo, int64_t now, const string& expected_issuer) {
  if (!c.is_object()) bad("not a JSON object");
  for (const string& k : c.object_keys())
    if (k != "signature" && !kTbsFields.count(k)) bad("unknown field '" + k + "' (unsigned data is not allowed)");
  if (req_int(c, "version") != 1) bad("unsupported version");
  CertCheck out;
  out.serial = req_str(c, "serial");
  out.subject = req_str(c, "subject");
  out.issuer = req_str(c, "issuer");
  out.not_before = req_int(c, "not_before");
  out.not_after = req_int(c, "not_after");
  out.public_key_algo = req_str(c, "public_key_algo");
  const string pk_b64 = req_str(c, "public_key"), sig_algo = req_str(c, "signature_algo"), sig_b64 = req_str(c, "signature");
  if (out.subject.empty() || out.issuer.empty()) bad("empty subject or issuer");
  if (!is_signature(ca_algo)) throw PqError(ExitCode::Unsupported, "CA algorithm must be ML-DSA");
  if (sig_algo != algo_name(ca_algo)) bad("signature_algo '" + sig_algo + "' does not match the CA key algorithm " + algo_name(ca_algo));

  Bytes sig;
  try {
    sig = from_base64(sig_b64);
  } catch (const PqError& e) {
    bad(string("signature is not valid base64 (") + e.what() + ")");
  }
  // 1. signature first: tampering with ANY signed field is reported as a signature failure
  const string tbs = canonical_tbs(c);
  bool ok = false;
  try {
    ok = dsa_verify(ca_pub, ca_algo, reinterpret_cast<const uint8_t*>(tbs.data()), tbs.size(), sig, cert_context());
  } catch (const PqError& e) {
    if (e.code() == ExitCode::BadSignature) bad(string("malformed signature: ") + e.what());
    throw;
  }
  if (!ok) throw PqError(ExitCode::VerifyFailed, "certificate signature is INVALID (certificate was modified or signed by another CA)");
  // 2. policy checks on the (now authentic) content
  if (!expected_issuer.empty() && out.issuer != expected_issuer) bad("issuer '" + out.issuer + "' != expected '" + expected_issuer + "'");
  if (now < out.not_before) bad("not yet valid");
  if (now > out.not_after) bad("expired");
  Algo salgo;
  try {
    salgo = parse_algo(out.public_key_algo);
  } catch (const PqError&) {
    bad("unsupported public_key_algo '" + out.public_key_algo + "'");
  }
  try {
    out.subject_key = load_public_key(from_base64(pk_b64), KeyFormat::Der, salgo);
  } catch (const PqError& e) {
    bad(string("subject public key is invalid: ") + e.what());
  }
  return out;
}

}  // namespace pq
