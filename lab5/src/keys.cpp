#include "sig/keys.hpp"

#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

#include <cstring>

#include "sig/encoding.hpp"

namespace sig {

namespace {

struct BioDeleter {
  void operator()(BIO* b) const { BIO_free_all(b); }
};
using BioPtr = std::unique_ptr<BIO, BioDeleter>;

struct CtxDeleter {
  void operator()(EVP_PKEY_CTX* c) const { EVP_PKEY_CTX_free(c); }
};
using CtxPtr = std::unique_ptr<EVP_PKEY_CTX, CtxDeleter>;

struct BnDeleter {
  void operator()(BIGNUM* b) const { BN_clear_free(b); }
};
using BnPtr = std::unique_ptr<BIGNUM, BnDeleter>;

constexpr std::size_t kMaxKeyFileBytes = 64 * 1024;

[[noreturn]] void fail(ExitCode c, const std::string& msg) {
  ERR_clear_error();  // never surface raw OpenSSL error strings to the user
  throw SigError(c, msg);
}

// Never prompt for a passphrase: encrypted keys are rejected (fail closed).
int no_password_cb(char*, int, int, void*) { return 0; }

Bytes bio_to_bytes(BIO* bio) {
  char* p = nullptr;
  const long n = BIO_get_mem_data(bio, &p);
  if (n < 0 || !p) fail(ExitCode::Internal, "BIO read failed");
  return Bytes(reinterpret_cast<std::uint8_t*>(p), reinterpret_cast<std::uint8_t*>(p) + n);
}

bool looks_like_pem(const Bytes& d) {
  static const char tag[] = "-----BEGIN ";
  std::size_t i = 0;
  while (i < d.size() && (d[i] == ' ' || d[i] == '\t' || d[i] == '\r' || d[i] == '\n')) ++i;
  return d.size() - i >= sizeof(tag) - 1 && std::memcmp(d.data() + i, tag, sizeof(tag) - 1) == 0;
}

KeyFormat resolve_format(const Bytes& d, KeyFormat fmt) {
  if (fmt != KeyFormat::Auto) return fmt;
  return looks_like_pem(d) ? KeyFormat::Pem : KeyFormat::Der;
}

std::string ec_group_name(EVP_PKEY* k) {
  char buf[64] = {0};
  std::size_t len = 0;
  if (EVP_PKEY_get_utf8_string_param(k, OSSL_PKEY_PARAM_GROUP_NAME, buf, sizeof(buf), &len) != 1)
    fail(ExitCode::BadKey, "EC key uses unsupported/explicit curve parameters");
  return std::string(buf, len);
}

void validate_for_algo(EVP_PKEY* k, Algo algo, bool is_private) {
  if (is_ecdsa(algo)) {
    if (!EVP_PKEY_is_a(k, "EC")) fail(ExitCode::AlgoMismatch, "key is not an EC key but --algo is " + algo_name(algo));
    const std::string g = ec_group_name(k);
    const bool is256 = (g == "prime256v1" || g == "P-256" || g == "secp256r1");
    const bool is384 = (g == "secp384r1" || g == "P-384");
    if (!is256 && !is384) fail(ExitCode::AlgoMismatch, "EC key uses unsupported curve '" + g + "'");
    if ((algo == Algo::EcdsaP256) != is256)
      fail(ExitCode::AlgoMismatch, "key curve is " + g + " but --algo is " + algo_name(algo));
  } else {
    if (!EVP_PKEY_is_a(k, "RSA")) fail(ExitCode::AlgoMismatch, "key is not an RSA key but --algo is rsa-pss-3072");
    if (EVP_PKEY_get_bits(k) != static_cast<int>(kRsaModulusBits))
      fail(ExitCode::BadKey, "RSA modulus must be exactly 3072 bits");
    BIGNUM* e_raw = nullptr;
    if (EVP_PKEY_get_bn_param(k, OSSL_PKEY_PARAM_RSA_E, &e_raw) != 1) fail(ExitCode::BadKey, "cannot read RSA public exponent");
    BnPtr e(e_raw);
    if (!BN_is_odd(e.get()) || BN_num_bits(e.get()) < 17 || BN_num_bits(e.get()) > 256)
      fail(ExitCode::BadKey, "RSA public exponent must be odd and in [65537, 2^256)");
  }
  CtxPtr ctx(EVP_PKEY_CTX_new_from_pkey(nullptr, k, nullptr));
  if (!ctx) fail(ExitCode::Internal, "cannot create key-check context");
  const int ok = is_private ? EVP_PKEY_check(ctx.get()) : EVP_PKEY_public_check(ctx.get());
  if (ok != 1) fail(ExitCode::BadKey, std::string(is_private ? "private" : "public") + " key failed structural validation");
}

}  // namespace

PKey generate_key(Algo algo) {
  EVP_PKEY* raw = nullptr;
  switch (algo) {
    case Algo::EcdsaP256: raw = EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-256"); break;
    case Algo::EcdsaP384: raw = EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-384"); break;
    case Algo::RsaPss3072: raw = EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", static_cast<std::size_t>(kRsaModulusBits)); break;
  }
  if (!raw) fail(ExitCode::Internal, "key generation failed");
  return PKey(raw);  // RSA public exponent defaults to 65537
}

Bytes encode_private_key(const PKey& key, KeyFormat fmt) {
  BioPtr bio(BIO_new(BIO_s_mem()));
  if (!bio) fail(ExitCode::Internal, "BIO allocation failed");
  int ok;
  if (fmt == KeyFormat::Der)
    ok = i2d_PKCS8PrivateKey_bio(bio.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr);
  else
    ok = PEM_write_bio_PrivateKey(bio.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr);
  if (ok != 1) fail(ExitCode::Internal, "private key serialisation failed");
  return bio_to_bytes(bio.get());
}

Bytes encode_public_key(const PKey& key, KeyFormat fmt) {
  BioPtr bio(BIO_new(BIO_s_mem()));
  if (!bio) fail(ExitCode::Internal, "BIO allocation failed");
  const int ok = (fmt == KeyFormat::Der) ? i2d_PUBKEY_bio(bio.get(), key.get()) : PEM_write_bio_PUBKEY(bio.get(), key.get());
  if (ok != 1) fail(ExitCode::Internal, "public key serialisation failed");
  return bio_to_bytes(bio.get());
}

PKey load_private_key(const Bytes& data, KeyFormat fmt, Algo algo) {
  if (data.empty() || data.size() > kMaxKeyFileBytes) fail(ExitCode::BadKey, "private key file is empty or too large");
  BioPtr bio(BIO_new_mem_buf(data.data(), static_cast<int>(data.size())));
  if (!bio) fail(ExitCode::Internal, "BIO allocation failed");
  EVP_PKEY* k = (resolve_format(data, fmt) == KeyFormat::Pem) ? PEM_read_bio_PrivateKey(bio.get(), nullptr, no_password_cb, nullptr)
                                                              : d2i_PrivateKey_bio(bio.get(), nullptr);
  if (!k) fail(ExitCode::BadKey, "cannot parse private key (malformed, corrupted, truncated or encrypted)");
  PKey key(k);
  validate_for_algo(key.get(), algo, /*is_private=*/true);
  return key;
}

PKey load_public_key(const Bytes& data, KeyFormat fmt, Algo algo) {
  if (data.empty() || data.size() > kMaxKeyFileBytes) fail(ExitCode::BadKey, "public key file is empty or too large");
  BioPtr bio(BIO_new_mem_buf(data.data(), static_cast<int>(data.size())));
  if (!bio) fail(ExitCode::Internal, "BIO allocation failed");
  EVP_PKEY* k = (resolve_format(data, fmt) == KeyFormat::Pem) ? PEM_read_bio_PUBKEY(bio.get(), nullptr, no_password_cb, nullptr)
                                                              : d2i_PUBKEY_bio(bio.get(), nullptr);
  if (!k) fail(ExitCode::BadKey, "cannot parse public key (malformed, corrupted or truncated)");
  PKey key(k);
  validate_for_algo(key.get(), algo, /*is_private=*/false);
  return key;
}

std::string public_key_fingerprint(const PKey& key) {
  return to_hex(digest(Hash::Sha256, encode_public_key(key, KeyFormat::Der)));
}

Bytes ec_private_scalar(const PKey& key, Algo algo) {
  BIGNUM* raw = nullptr;
  if (EVP_PKEY_get_bn_param(key.get(), OSSL_PKEY_PARAM_PRIV_KEY, &raw) != 1) fail(ExitCode::BadKey, "key has no private scalar");
  BnPtr d(raw);
  Bytes out(ecdsa_field_bytes(algo));
  if (BN_bn2binpad(d.get(), out.data(), static_cast<int>(out.size())) < 0) fail(ExitCode::BadKey, "private scalar too large");
  return out;
}

Bytes ec_public_point_uncompressed(const PKey& key) {
  std::size_t len = 0;
  if (EVP_PKEY_get_octet_string_param(key.get(), OSSL_PKEY_PARAM_PUB_KEY, nullptr, 0, &len) != 1 || len == 0)
    fail(ExitCode::BadKey, "key has no public point");
  Bytes out(len);
  if (EVP_PKEY_get_octet_string_param(key.get(), OSSL_PKEY_PARAM_PUB_KEY, out.data(), out.size(), &len) != 1)
    fail(ExitCode::BadKey, "cannot read public point");
  out.resize(len);
  if (out.empty() || out[0] != 0x04) fail(ExitCode::BadKey, "public point is not in uncompressed form");
  return out;
}

}  // namespace sig
