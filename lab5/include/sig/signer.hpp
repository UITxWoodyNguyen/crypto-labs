// Signing / verification back ends.
//   ECDSA P-256 / P-384 : Crypto++ ECDSA_RFC6979 (deterministic nonces, RFC 6979)
//   RSA-PSS-3072        : OpenSSL EVP (SHA-256, MGF1-SHA-256, salt = hashLen, e = 65537, random salt)
// "Raw" signature = canonical in-memory form: ECDSA r||s (IEEE P1363, fixed width) / RSA big-endian s.
#pragma once
#include <memory>

#include "sig/common.hpp"
#include "sig/keys.hpp"

namespace sig {

class Signer {
 public:
  virtual ~Signer() = default;
  virtual Bytes sign(const std::uint8_t* msg, std::size_t len) const = 0;
  Bytes sign(const Bytes& m) const { return sign(m.data(), m.size()); }
};

class Verifier {
 public:
  virtual ~Verifier() = default;
  // true  = valid; false = well-formed but invalid.
  // throws SigError(BadSignature) when `raw_sig` has the wrong length for the algorithm.
  virtual bool verify(const std::uint8_t* msg, std::size_t len, const Bytes& raw_sig) const = 0;
  bool verify(const Bytes& m, const Bytes& raw_sig) const { return verify(m.data(), m.size(), raw_sig); }
};

std::unique_ptr<Signer> make_signer(const PKey& priv, Algo algo, Hash hash);
std::unique_ptr<Verifier> make_verifier(const PKey& pub, Algo algo, Hash hash);

// Key-less entry points used by the KAT runner (raw scalar / uncompressed point).
Bytes ecdsa_sign_raw(Algo algo, Hash hash, const Bytes& scalar_be, const Bytes& msg);
bool ecdsa_verify_raw(Algo algo, Hash hash, const Bytes& pub_uncompressed, const Bytes& msg, const Bytes& raw_sig);

// ---- Signature wire codec -------------------------------------------------------------
// encode: raw -> bytes to store/print.  decode: wire -> canonical raw (strict, length-checked).
//   Raw     binary canonical form (ECDSA r||s)       Der    binary ASN.1 ECDSA-Sig-Value (ECDSA only)
//   Hex     text; payload layout chosen by `fmt`     Base64 text; payload layout chosen by `fmt`
Bytes encode_signature(Algo algo, const Bytes& raw_sig, SigEncoding enc, SigFormat fmt);
Bytes decode_signature(Algo algo, const Bytes& wire, SigEncoding enc, SigFormat fmt);

Bytes ecdsa_p1363_to_der(Algo algo, const Bytes& raw);
Bytes ecdsa_der_to_p1363(Algo algo, const Bytes& der);  // strict DER, throws BadSignature

}  // namespace sig
