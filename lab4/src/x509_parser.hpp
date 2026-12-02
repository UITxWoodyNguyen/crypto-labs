// x509_parser.hpp - X.509 analysis & fail-closed signature verification (OpenSSL 3).
#pragma once
#include <string>

#include "json.hpp"
#include "util.hpp"

namespace lab4 {

struct CertOptions {
  bool allow_legacy = false;     // tolerate MD5/SHA-1 signatures, RSA < 2048 (demos only)
  bool ignore_validity = false;  // do not fail on expired / not-yet-valid certificates
};

struct CertReport {
  Json json;  // full structured dump (also written by `cert-verify --out`)
  std::string status;   // VERIFIED_WITH_ISSUER | SELF_SIGNED_VALID | UNVERIFIED_NO_ISSUER | FAILED
  bool ok = false;      // true only when the signature was cryptographically verified
};

// cert / issuer: PEM or DER bytes. issuer == nullptr => no external issuer supplied.
// Throws Error(EXIT_VERIFY) if the certificate cannot be parsed (malformed => fail closed).
CertReport analyze_certificate(const Bytes& cert, const Bytes* issuer, const CertOptions& opt);

// Convenience wrapper reading files from disk.
CertReport analyze_certificate_files(const std::string& cert_path, const std::string& issuer_path,
                                     const CertOptions& opt);

// Extract the raw DER bytes of TBSCertificate from a DER certificate (strict DER TLV walk).
// Returns empty vector if the structure is malformed.
Bytes extract_tbs_der(const Bytes& cert_der);

}  // namespace lab4
