#include "pq/keys.hpp"

#include <openssl/bio.h>
#include <openssl/core_names.h>
#include <openssl/err.h>
#include <openssl/params.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

#include <cstring>

#include "pq/encoding.hpp"

using namespace std;

namespace pq {

namespace {

struct BioDeleter {
  void operator()(BIO* b) const { BIO_free_all(b); }
};
using BioPtr = unique_ptr<BIO, BioDeleter>;
struct CtxDeleter {
  void operator()(EVP_PKEY_CTX* c) const { EVP_PKEY_CTX_free(c); }
};
using CtxPtr = unique_ptr<EVP_PKEY_CTX, CtxDeleter>;

constexpr size_t kMaxKeyFileBytes = 256 * 1024;

[[noreturn]] void fail(ExitCode c, const string& m) {
  ERR_clear_error();
  throw PqError(c, m);
}

int no_password_cb(char*, int, int, void*) { return 0; }  // never prompt: encrypted keys are rejected

Bytes bio_bytes(BIO* bio) {
  char* p = nullptr;
  const long n = BIO_get_mem_data(bio, &p);
  if (n < 0 || !p) fail(ExitCode::Internal, "BIO read failed");
  return Bytes(reinterpret_cast<uint8_t*>(p), reinterpret_cast<uint8_t*>(p) + n);
}

bool looks_like_pem(const Bytes& d) {
  static const char tag[] = "-----BEGIN ";
  size_t i = 0;
  while (i < d.size() && (d[i] == ' ' || d[i] == '\t' || d[i] == '\r' || d[i] == '\n')) ++i;
  return d.size() - i >= sizeof(tag) - 1 && memcmp(d.data() + i, tag, sizeof(tag) - 1) == 0;
}

Bytes get_octets(EVP_PKEY* k, const char* name) {
  size_t len = 0;
  if (EVP_PKEY_get_octet_string_param(k, name, nullptr, 0, &len) != 1 || len == 0)
    fail(ExitCode::BadKey, string("key has no '") + name + "' component");
  Bytes out(len);
  if (EVP_PKEY_get_octet_string_param(k, name, out.data(), out.size(), &len) != 1)
    fail(ExitCode::BadKey, string("cannot read '") + name + "'");
  out.resize(len);
  return out;
}

void validate(EVP_PKEY* k, Algo algo, bool is_private) {
  if (!EVP_PKEY_is_a(k, info(algo).openssl_name)) {
    string actual = "another key type";
    for (Algo a : all_algos())
      if (EVP_PKEY_is_a(k, info(a).openssl_name)) actual = info(a).cli_name;
    fail(ExitCode::AlgoMismatch, "key is " + actual + " but --algo is " + algo_name(algo));
  }
  if (get_octets(k, OSSL_PKEY_PARAM_PUB_KEY).size() != info(algo).public_key)
    fail(ExitCode::BadKey, "public key has the wrong size for " + algo_name(algo));
  if (is_private && get_octets(k, OSSL_PKEY_PARAM_PRIV_KEY).size() != info(algo).secret_key)
    fail(ExitCode::BadKey, "private key has the wrong size for " + algo_name(algo));
}

}  // namespace

PKey generate_key(Algo algo) {
  require_pq_support();
  EVP_PKEY* k = EVP_PKEY_Q_keygen(nullptr, nullptr, info(algo).openssl_name);
  if (!k) fail(ExitCode::Internal, "key generation failed");
  return PKey(k);
}

PKey generate_key_from_seed(Algo algo, const Bytes& seed) {
  require_pq_support();
  if (seed.size() != info(algo).seed) fail(ExitCode::Usage, "wrong seed length for " + algo_name(algo));
  CtxPtr ctx(EVP_PKEY_CTX_new_from_name(nullptr, info(algo).openssl_name, nullptr));
  if (!ctx || EVP_PKEY_keygen_init(ctx.get()) != 1) fail(ExitCode::Internal, "keygen init failed");
  OSSL_PARAM p[2] = {OSSL_PARAM_construct_octet_string("seed", const_cast<uint8_t*>(seed.data()), seed.size()), OSSL_PARAM_construct_end()};
  if (EVP_PKEY_CTX_set_params(ctx.get(), p) != 1) fail(ExitCode::Internal, "this OpenSSL does not accept a keygen seed");
  EVP_PKEY* k = nullptr;
  if (EVP_PKEY_generate(ctx.get(), &k) != 1 || !k) fail(ExitCode::Internal, "seeded key generation failed");
  return PKey(k);
}

PKey import_public_raw(Algo algo, const Bytes& raw) {
  require_pq_support();
  if (raw.size() != info(algo).public_key)
    fail(ExitCode::BadKey, "public key has " + to_string(raw.size()) + " bytes, expected " + to_string(info(algo).public_key));
  CtxPtr ctx(EVP_PKEY_CTX_new_from_name(nullptr, info(algo).openssl_name, nullptr));
  if (!ctx || EVP_PKEY_fromdata_init(ctx.get()) != 1) fail(ExitCode::Internal, "import init failed");
  OSSL_PARAM p[2] = {OSSL_PARAM_construct_octet_string("pub", const_cast<uint8_t*>(raw.data()), raw.size()), OSSL_PARAM_construct_end()};
  EVP_PKEY* k = nullptr;
  if (EVP_PKEY_fromdata(ctx.get(), &k, EVP_PKEY_PUBLIC_KEY, p) != 1 || !k) fail(ExitCode::BadKey, "public key rejected by validation");
  return PKey(k);
}

Bytes encode_private_key(const PKey& key, KeyFormat fmt) {
  BioPtr bio(BIO_new(BIO_s_mem()));
  if (!bio) fail(ExitCode::Internal, "BIO allocation failed");
  const int ok = (fmt == KeyFormat::Der) ? i2d_PKCS8PrivateKey_bio(bio.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr)
                                         : PEM_write_bio_PrivateKey(bio.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr);
  if (ok != 1) fail(ExitCode::Internal, "private key serialisation failed");
  return bio_bytes(bio.get());
}

Bytes encode_public_key(const PKey& key, KeyFormat fmt) {
  BioPtr bio(BIO_new(BIO_s_mem()));
  if (!bio) fail(ExitCode::Internal, "BIO allocation failed");
  const int ok = (fmt == KeyFormat::Der) ? i2d_PUBKEY_bio(bio.get(), key.get()) : PEM_write_bio_PUBKEY(bio.get(), key.get());
  if (ok != 1) fail(ExitCode::Internal, "public key serialisation failed");
  return bio_bytes(bio.get());
}

PKey load_private_key(const Bytes& data, KeyFormat fmt, Algo algo) {
  require_pq_support();
  if (data.empty() || data.size() > kMaxKeyFileBytes) fail(ExitCode::BadKey, "private key file is empty or too large");
  BioPtr bio(BIO_new_mem_buf(data.data(), static_cast<int>(data.size())));
  const bool pem = (fmt == KeyFormat::Auto) ? looks_like_pem(data) : (fmt == KeyFormat::Pem);
  EVP_PKEY* k = pem ? PEM_read_bio_PrivateKey(bio.get(), nullptr, no_password_cb, nullptr) : d2i_PrivateKey_bio(bio.get(), nullptr);
  if (!k) fail(ExitCode::BadKey, "cannot parse private key (malformed, corrupted, truncated or encrypted)");
  PKey key(k);
  validate(key.get(), algo, true);
  return key;
}

PKey load_public_key(const Bytes& data, KeyFormat fmt, Algo algo) {
  require_pq_support();
  if (data.empty() || data.size() > kMaxKeyFileBytes) fail(ExitCode::BadKey, "public key file is empty or too large");
  BioPtr bio(BIO_new_mem_buf(data.data(), static_cast<int>(data.size())));
  const bool pem = (fmt == KeyFormat::Auto) ? looks_like_pem(data) : (fmt == KeyFormat::Pem);
  EVP_PKEY* k = pem ? PEM_read_bio_PUBKEY(bio.get(), nullptr, no_password_cb, nullptr) : d2i_PUBKEY_bio(bio.get(), nullptr);
  if (!k) fail(ExitCode::BadKey, "cannot parse public key (malformed, corrupted or truncated)");
  PKey key(k);
  validate(key.get(), algo, false);
  return key;
}

Bytes raw_public_key(const PKey& key) { return get_octets(key.get(), OSSL_PKEY_PARAM_PUB_KEY); }
Bytes raw_private_key(const PKey& key) { return get_octets(key.get(), OSSL_PKEY_PARAM_PRIV_KEY); }

string public_key_fingerprint(const PKey& key) {
  const Bytes der = encode_public_key(key, KeyFormat::Der);
  unsigned char md[EVP_MAX_MD_SIZE];
  unsigned int n = 0;
  if (EVP_Digest(der.data(), der.size(), md, &n, EVP_sha256(), nullptr) != 1) fail(ExitCode::Internal, "digest failed");
  return to_hex(Bytes(md, md + n));
}

}  // namespace pq
