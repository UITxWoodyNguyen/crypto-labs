#include "sig/signer.hpp"

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rsa.h>

#include <algorithm>
#include <cstddef>

#include "cryptopp_headers.hpp"
#include "sig/encoding.hpp"

namespace sig {

namespace {

const std::uint8_t kZero = 0;

// ---------------------------------------------------------------- Crypto++ ECDSA --------------
using EcPub = CryptoPP::ECDSA<CryptoPP::ECP, CryptoPP::SHA256>::PublicKey;    // key types do not depend on H
using EcPriv = CryptoPP::ECDSA<CryptoPP::ECP, CryptoPP::SHA256>::PrivateKey;

CryptoPP::OID curve_oid(Algo a) {
  return a == Algo::EcdsaP256 ? CryptoPP::ASN1::secp256r1() : CryptoPP::ASN1::secp384r1();
}

EcPriv make_ec_private(Algo a, const Bytes& scalar) {
  if (scalar.size() != ecdsa_field_bytes(a)) throw SigError(ExitCode::BadKey, "ECDSA private scalar has wrong length");
  EcPriv key;
  key.Initialize(curve_oid(a), CryptoPP::Integer(scalar.data(), scalar.size()));
  CryptoPP::AutoSeededRandomPool rng;
  if (!key.Validate(rng, 3)) throw SigError(ExitCode::BadKey, "ECDSA private key failed validation");
  return key;
}

EcPub make_ec_public(Algo a, const Bytes& point) {
  if (point.size() != 1 + 2 * ecdsa_field_bytes(a) || point[0] != 0x04)
    throw SigError(ExitCode::BadKey, "ECDSA public point must be uncompressed (04||X||Y)");
  CryptoPP::DL_GroupParameters_EC<CryptoPP::ECP> params(curve_oid(a));
  CryptoPP::ECP::Point q;
  if (!params.GetCurve().DecodePoint(q, point.data(), point.size()))
    throw SigError(ExitCode::BadKey, "ECDSA public point could not be decoded");
  EcPub key;
  key.Initialize(params, q);
  CryptoPP::AutoSeededRandomPool rng;
  if (!key.Validate(rng, 3)) throw SigError(ExitCode::BadKey, "ECDSA public key failed validation (point not on curve?)");
  return key;
}

template <class H>
class EcdsaSigner final : public Signer {
 public:
  EcdsaSigner(Algo a, const Bytes& scalar) : signer_(make_ec_private(a, scalar)) {}
  Bytes sign(const std::uint8_t* m, std::size_t n) const override {
    Bytes out(signer_.MaxSignatureLength());
    // ECDSA_RFC6979 derives k = HMAC_DRBG(x, H(m)); the RNG argument is only consumed by blinding.
    const std::size_t len = signer_.SignMessage(rng_, n ? m : &kZero, n, out.data());
    out.resize(len);
    return out;
  }

 private:
  typename CryptoPP::ECDSA_RFC6979<CryptoPP::ECP, H>::Signer signer_;
  mutable CryptoPP::AutoSeededRandomPool rng_;
};

template <class H>
class EcdsaVerifier final : public Verifier {
 public:
  EcdsaVerifier(Algo a, const Bytes& point) : algo_(a), verifier_(make_ec_public(a, point)) {}
  bool verify(const std::uint8_t* m, std::size_t n, const Bytes& sig) const override {
    if (sig.size() != raw_signature_size(algo_))
      throw SigError(ExitCode::BadSignature, "ECDSA signature must be " + std::to_string(raw_signature_size(algo_)) + " bytes (r||s)");
    return verifier_.VerifyMessage(n ? m : &kZero, n, sig.data(), sig.size());
  }

 private:
  Algo algo_;
  typename CryptoPP::ECDSA<CryptoPP::ECP, H>::Verifier verifier_;
};

std::unique_ptr<Signer> make_ecdsa_signer(Algo a, Hash h, const Bytes& scalar) {
  check_hash_policy(a, h);
  if (h == Hash::Sha256) return std::make_unique<EcdsaSigner<CryptoPP::SHA256>>(a, scalar);
  return std::make_unique<EcdsaSigner<CryptoPP::SHA384>>(a, scalar);
}

std::unique_ptr<Verifier> make_ecdsa_verifier(Algo a, Hash h, const Bytes& point) {
  check_hash_policy(a, h);
  if (h == Hash::Sha256) return std::make_unique<EcdsaVerifier<CryptoPP::SHA256>>(a, point);
  return std::make_unique<EcdsaVerifier<CryptoPP::SHA384>>(a, point);
}

// ---------------------------------------------------------------- OpenSSL RSA-PSS -------------
struct MdCtxDeleter {
  void operator()(EVP_MD_CTX* c) const { EVP_MD_CTX_free(c); }
};
using MdCtx = std::unique_ptr<EVP_MD_CTX, MdCtxDeleter>;

[[noreturn]] void ossl_internal(const char* what) {
  ERR_clear_error();
  throw SigError(ExitCode::Internal, what);
}

void configure_pss(EVP_PKEY_CTX* pctx, const EVP_MD* md, int salt_len) {
  if (EVP_PKEY_CTX_set_rsa_padding(pctx, RSA_PKCS1_PSS_PADDING) <= 0 ||
      EVP_PKEY_CTX_set_rsa_pss_saltlen(pctx, salt_len) <= 0 ||  // explicit hashLen: verify() rejects any other salt length
      EVP_PKEY_CTX_set_rsa_mgf1_md(pctx, md) <= 0)
    ossl_internal("cannot configure RSA-PSS parameters");
}

class RsaPssSigner final : public Signer {
 public:
  RsaPssSigner(const PKey& k, Hash h) : md_(h == Hash::Sha256 ? EVP_sha256() : EVP_sha384()), salt_(static_cast<int>(hash_size(h))) {
    EVP_PKEY_up_ref(k.get());
    key_.reset(k.get());
  }
  Bytes sign(const std::uint8_t* m, std::size_t n) const override {
    MdCtx ctx(EVP_MD_CTX_new());
    EVP_PKEY_CTX* pctx = nullptr;
    if (!ctx || EVP_DigestSignInit(ctx.get(), &pctx, md_, nullptr, key_.get()) != 1) ossl_internal("RSA-PSS sign init failed");
    configure_pss(pctx, md_, salt_);
    std::size_t siglen = static_cast<std::size_t>(EVP_PKEY_get_size(key_.get()));
    Bytes sig(siglen);
    if (EVP_DigestSign(ctx.get(), sig.data(), &siglen, n ? m : &kZero, n) != 1) ossl_internal("RSA-PSS signing failed");
    sig.resize(siglen);
    return sig;
  }

 private:
  PKey key_;
  const EVP_MD* md_;
  int salt_;
};

class RsaPssVerifier final : public Verifier {
 public:
  RsaPssVerifier(const PKey& k, Hash h) : md_(h == Hash::Sha256 ? EVP_sha256() : EVP_sha384()), salt_(static_cast<int>(hash_size(h))) {
    EVP_PKEY_up_ref(k.get());
    key_.reset(k.get());
  }
  bool verify(const std::uint8_t* m, std::size_t n, const Bytes& sig) const override {
    if (sig.size() != kRsaModulusBytes) throw SigError(ExitCode::BadSignature, "RSA-PSS-3072 signature must be 384 bytes");
    MdCtx ctx(EVP_MD_CTX_new());
    EVP_PKEY_CTX* pctx = nullptr;
    if (!ctx || EVP_DigestVerifyInit(ctx.get(), &pctx, md_, nullptr, key_.get()) != 1) ossl_internal("RSA-PSS verify init failed");
    configure_pss(pctx, md_, salt_);
    const int rc = EVP_DigestVerify(ctx.get(), sig.data(), sig.size(), n ? m : &kZero, n);
    ERR_clear_error();  // a failed verification must not leave details behind or change behaviour
    return rc == 1;
  }

 private:
  PKey key_;
  const EVP_MD* md_;
  int salt_;
};

}  // namespace

std::unique_ptr<Signer> make_signer(const PKey& priv, Algo algo, Hash hash) {
  check_hash_policy(algo, hash);
  if (is_ecdsa(algo)) return make_ecdsa_signer(algo, hash, ec_private_scalar(priv, algo));
  return std::make_unique<RsaPssSigner>(priv, hash);
}

std::unique_ptr<Verifier> make_verifier(const PKey& pub, Algo algo, Hash hash) {
  check_hash_policy(algo, hash);
  if (is_ecdsa(algo)) return make_ecdsa_verifier(algo, hash, ec_public_point_uncompressed(pub));
  return std::make_unique<RsaPssVerifier>(pub, hash);
}

Bytes ecdsa_sign_raw(Algo algo, Hash hash, const Bytes& scalar_be, const Bytes& msg) {
  if (!is_ecdsa(algo)) throw SigError(ExitCode::Unsupported, "ecdsa_sign_raw requires an ECDSA algorithm");
  return make_ecdsa_signer(algo, hash, scalar_be)->sign(msg);
}

bool ecdsa_verify_raw(Algo algo, Hash hash, const Bytes& pub, const Bytes& msg, const Bytes& raw_sig) {
  if (!is_ecdsa(algo)) throw SigError(ExitCode::Unsupported, "ecdsa_verify_raw requires an ECDSA algorithm");
  return make_ecdsa_verifier(algo, hash, pub)->verify(msg, raw_sig);
}

// ---------------------------------------------------------------- DER <-> P1363 --------------
namespace {
void put_der_int(Bytes& out, const std::uint8_t* v, std::size_t n) {
  std::size_t i = 0;
  while (i + 1 < n && v[i] == 0) ++i;  // strip leading zeros (keep one byte)
  const bool pad = (v[i] & 0x80) != 0;
  out.push_back(0x02);
  out.push_back(static_cast<std::uint8_t>(n - i + (pad ? 1 : 0)));
  if (pad) out.push_back(0x00);
  out.insert(out.end(), v + i, v + n);
}

// Parses one canonical positive INTEGER, returns it left-padded to `width` bytes.
Bytes get_der_int(const Bytes& d, std::size_t& pos, std::size_t width) {
  auto bad = [](const char* m) { return SigError(ExitCode::BadSignature, std::string("malformed DER ECDSA signature: ") + m); };
  if (pos + 2 > d.size() || d[pos] != 0x02) throw bad("expected INTEGER");
  const std::size_t len = d[pos + 1];
  if (len == 0 || (len & 0x80) || pos + 2 + len > d.size()) throw bad("bad INTEGER length");
  const std::uint8_t* v = d.data() + pos + 2;
  if (v[0] & 0x80) throw bad("negative INTEGER");
  if (len > 1 && v[0] == 0x00 && !(v[1] & 0x80)) throw bad("non-minimal INTEGER");
  std::size_t skip = (v[0] == 0x00 && len > 1) ? 1 : 0;
  if (len - skip > width) throw bad("INTEGER too large for curve");
  Bytes out(width, 0);
  std::copy(v + skip, v + len, out.begin() + static_cast<std::ptrdiff_t>(width - (len - skip)));
  pos += 2 + len;
  return out;
}
}  // namespace

Bytes ecdsa_p1363_to_der(Algo algo, const Bytes& raw) {
  if (!is_ecdsa(algo)) throw SigError(ExitCode::Unsupported, "DER signatures exist only for ECDSA (RSA-PSS signatures are a raw octet string)");
  const std::size_t fb = ecdsa_field_bytes(algo);
  if (raw.size() != 2 * fb) throw SigError(ExitCode::BadSignature, "ECDSA raw signature has wrong length");
  Bytes body;
  put_der_int(body, raw.data(), fb);
  put_der_int(body, raw.data() + fb, fb);
  Bytes out{0x30, static_cast<std::uint8_t>(body.size())};
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

Bytes ecdsa_der_to_p1363(Algo algo, const Bytes& der) {
  if (!is_ecdsa(algo)) throw SigError(ExitCode::Unsupported, "DER signatures exist only for ECDSA (RSA-PSS signatures are a raw octet string)");
  const std::size_t fb = ecdsa_field_bytes(algo);
  if (der.size() < 8 || der[0] != 0x30 || (der[1] & 0x80) || static_cast<std::size_t>(der[1]) + 2 != der.size())
    throw SigError(ExitCode::BadSignature, "malformed DER ECDSA signature: bad SEQUENCE");
  std::size_t pos = 2;
  Bytes r = get_der_int(der, pos, fb);
  Bytes s = get_der_int(der, pos, fb);
  if (pos != der.size()) throw SigError(ExitCode::BadSignature, "malformed DER ECDSA signature: trailing data");
  r.insert(r.end(), s.begin(), s.end());
  return r;
}

// ---------------------------------------------------------------- wire codec ------------------
Bytes encode_signature(Algo algo, const Bytes& raw, SigEncoding enc, SigFormat fmt) {
  if (enc == SigEncoding::Default) enc = SigEncoding::Raw;
  const bool want_der = (enc == SigEncoding::Der) || ((enc == SigEncoding::Hex || enc == SigEncoding::Base64) && fmt == SigFormat::Der);
  const Bytes payload = want_der ? ecdsa_p1363_to_der(algo, raw) : raw;
  std::string text;
  switch (enc) {
    case SigEncoding::Raw:
    case SigEncoding::Der: return payload;
    case SigEncoding::Hex: text = to_hex(payload) + "\n"; break;
    case SigEncoding::Base64: text = to_base64(payload) + "\n"; break;
    default: throw SigError(ExitCode::Unsupported, "unsupported signature encoding");
  }
  return Bytes(text.begin(), text.end());
}

Bytes decode_signature(Algo algo, const Bytes& wire, SigEncoding enc, SigFormat fmt) {
  if (enc == SigEncoding::Default) enc = SigEncoding::Raw;
  Bytes payload;
  bool der = false;
  try {
    switch (enc) {
      case SigEncoding::Raw: payload = wire; break;
      case SigEncoding::Der: payload = wire; der = true; break;
      case SigEncoding::Hex: payload = from_hex(std::string(wire.begin(), wire.end())); der = (fmt == SigFormat::Der); break;
      case SigEncoding::Base64: payload = from_base64(std::string(wire.begin(), wire.end())); der = (fmt == SigFormat::Der); break;
      default: throw SigError(ExitCode::Unsupported, "unsupported signature encoding");
    }
  } catch (const SigError& e) {
    if (e.code() == ExitCode::Usage) throw SigError(ExitCode::BadSignature, std::string("malformed signature text: ") + e.what());
    throw;
  }
  Bytes raw = der ? ecdsa_der_to_p1363(algo, payload) : payload;
  if (raw.size() != raw_signature_size(algo))
    throw SigError(ExitCode::BadSignature, "signature has " + std::to_string(raw.size()) + " bytes, expected " + std::to_string(raw_signature_size(algo)));
  return raw;
}

}  // namespace sig
