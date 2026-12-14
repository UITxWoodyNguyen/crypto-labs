#include "pq/kem.hpp"

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/params.h>

using namespace std;

namespace pq {

namespace {
struct CtxDeleter {
  void operator()(EVP_PKEY_CTX* c) const { EVP_PKEY_CTX_free(c); }
};
using CtxPtr = unique_ptr<EVP_PKEY_CTX, CtxDeleter>;

[[noreturn]] void internal(const char* m) {
  ERR_clear_error();
  throw PqError(ExitCode::Internal, m);
}
void need_kem(Algo a) {
  if (!is_kem(a)) throw PqError(ExitCode::AlgoMismatch, algo_name(a) + " is a signature scheme, not a KEM (use an mlkem-* algorithm)");
}
}  // namespace

EncapsResult kem_encapsulate(const PKey& pub, Algo algo, const Bytes* ikme) {
  need_kem(algo);
  if (!EVP_PKEY_is_a(pub.get(), info(algo).openssl_name)) throw PqError(ExitCode::AlgoMismatch, "public key is not " + algo_name(algo));
  if (ikme && ikme->size() != 32) throw PqError(ExitCode::Usage, "ikme must be 32 bytes");
  CtxPtr ctx(EVP_PKEY_CTX_new_from_pkey(nullptr, pub.get(), nullptr));
  if (!ctx) internal("KEM context allocation failed");
  OSSL_PARAM params[2];
  params[0] = ikme ? OSSL_PARAM_construct_octet_string("ikme", const_cast<uint8_t*>(ikme->data()), ikme->size()) : OSSL_PARAM_construct_end();
  params[1] = OSSL_PARAM_construct_end();
  if (EVP_PKEY_encapsulate_init(ctx.get(), params) != 1) internal("encapsulate init failed");
  EncapsResult r;
  size_t ctlen = info(algo).output, sslen = kMlKemSharedSecretBytes;
  r.ciphertext.resize(ctlen);
  r.shared_secret.resize(sslen);
  if (EVP_PKEY_encapsulate(ctx.get(), r.ciphertext.data(), &ctlen, r.shared_secret.data(), &sslen) != 1) internal("encapsulation failed");
  if (ctlen != info(algo).output || sslen != kMlKemSharedSecretBytes) internal("unexpected ML-KEM output size");
  return r;
}

Bytes kem_decapsulate(const PKey& priv, Algo algo, const Bytes& ct) {
  need_kem(algo);
  if (ct.size() != info(algo).output)
    throw PqError(ExitCode::BadSignature, algo_name(algo) + " ciphertext must be " + to_string(info(algo).output) + " bytes (got " + to_string(ct.size()) + ")");
  if (!EVP_PKEY_is_a(priv.get(), info(algo).openssl_name)) throw PqError(ExitCode::AlgoMismatch, "private key is not " + algo_name(algo));
  CtxPtr ctx(EVP_PKEY_CTX_new_from_pkey(nullptr, priv.get(), nullptr));
  if (!ctx || EVP_PKEY_decapsulate_init(ctx.get(), nullptr) != 1) internal("decapsulate init failed");
  Bytes ss(kMlKemSharedSecretBytes);
  size_t sslen = ss.size();
  if (EVP_PKEY_decapsulate(ctx.get(), ss.data(), &sslen, ct.data(), ct.size()) != 1) internal("decapsulation failed");
  ss.resize(sslen);
  return ss;
}

}  // namespace pq
