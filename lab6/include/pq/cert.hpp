// Minimal post-quantum certificate: a JSON document binding a subject name to a public key, signed by an ML-DSA CA.
//
//  {"version":1, "serial":"<32 hex>", "subject":"alice", "issuer":"PQ-CA",
//   "not_before":<unix>, "not_after":<unix>,
//   "public_key_algo":"mldsa-44", "public_key":"<base64 SPKI DER>",
//   "signature_algo":"mldsa-65", "signature":"<base64 ML-DSA signature>"}
//
// The signature covers the canonical TBS = compact JSON (sorted keys) of every field except "signature",
// signed with the ML-DSA context string "pq-cert-v1" (domain separation: a signature over the same bytes made
// for another purpose does not verify as a certificate). Unknown fields are rejected (fail closed) so that no
// unsigned data can ride along.
#pragma once
#include <string>

#include "pq/common.hpp"
#include "pq/json.hpp"
#include "pq/keys.hpp"

namespace pq {

using namespace std;

constexpr const char* kCertContext = "pq-cert-v1";

struct CertIssueRequest {
  string subject, issuer = "PQ-CA";
  Algo subject_algo;                 // ML-DSA (signing) or ML-KEM (key-exchange) subject key
  const PKey* subject_pub = nullptr;
  Algo ca_algo = Algo::MlDsa44;      // must be an ML-DSA parameter set
  const PKey* ca_priv = nullptr;
  int64_t not_before = 0, not_after = 0;  // unix seconds
  bool deterministic = false;
};

Json issue_certificate(const CertIssueRequest& req);

struct CertCheck {
  string subject, issuer, public_key_algo, serial;
  int64_t not_before = 0, not_after = 0;
  PKey subject_key;
};

// Throws PqError(CertInvalid) for structural/policy problems (bad fields, issuer mismatch, outside validity window),
// PqError(AlgoMismatch/BadKey) for key problems. Returns normally ONLY if the signature verifies.
// Signature failure => PqError(VerifyFailed) so callers can distinguish "tampered" from "malformed".
CertCheck verify_certificate(const Json& cert, const PKey& ca_pub, Algo ca_algo, int64_t now,
                             const string& expected_issuer = "");

string canonical_tbs(const Json& cert);  // exposed for tests / report

}  // namespace pq
