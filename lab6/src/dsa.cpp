#include "pq/dsa.hpp"

#include <openssl/core_names.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/params.h>

using namespace std;

namespace pq {

namespace {
const uint8_t kZero = 0;

struct MdCtxDeleter {
  void operator()(EVP_MD_CTX* c) const { EVP_MD_CTX_free(c); }
};
using MdCtx = unique_ptr<EVP_MD_CTX, MdCtxDeleter>;

[[noreturn]] void internal(const char* m) {
  ERR_clear_error();
  throw PqError(ExitCode::Internal, m);
}

void need_signature_algo(Algo a) {
  if (!is_signature(a)) throw PqError(ExitCode::AlgoMismatch, algo_name(a) + " is a KEM and cannot sign (use an mldsa-* algorithm)");
}
void check_context(const Bytes& c) {
  if (c.size() > kMaxContextBytes) throw PqError(ExitCode::BadContext, "context string is longer than 255 bytes");
}
}  // namespace

Bytes dsa_sign(const PKey& priv, Algo algo, const uint8_t* msg, size_t len, const SignOptions& opt) {
  need_signature_algo(algo);
  check_context(opt.context);
  if (!EVP_PKEY_is_a(priv.get(), info(algo).openssl_name)) throw PqError(ExitCode::AlgoMismatch, "private key is not " + algo_name(algo));
  MdCtx ctx(EVP_MD_CTX_new());
  int det = opt.deterministic ? 1 : 0;
  OSSL_PARAM params[3];
  size_t n = 0;
  params[n++] = OSSL_PARAM_construct_int("deterministic", &det);
  if (!opt.context.empty())
    params[n++] = OSSL_PARAM_construct_octet_string("context-string", const_cast<uint8_t*>(opt.context.data()), opt.context.size());
  params[n] = OSSL_PARAM_construct_end();
  if (!ctx || EVP_DigestSignInit_ex(ctx.get(), nullptr, nullptr, nullptr, nullptr, priv.get(), params) != 1) internal("ML-DSA sign init failed");
  size_t siglen = info(algo).output;
  Bytes sig(siglen);
  if (EVP_DigestSign(ctx.get(), sig.data(), &siglen, len ? msg : &kZero, len) != 1) internal("ML-DSA signing failed");
  if (siglen != info(algo).output) internal("unexpected ML-DSA signature size");
  return sig;
}

bool dsa_verify(const PKey& pub, Algo algo, const uint8_t* msg, size_t len, const Bytes& sig, const Bytes& context) {
  need_signature_algo(algo);
  check_context(context);
  if (sig.size() != info(algo).output)
    throw PqError(ExitCode::BadSignature, algo_name(algo) + " signature must be " + to_string(info(algo).output) + " bytes (got " + to_string(sig.size()) + ")");
  if (!EVP_PKEY_is_a(pub.get(), info(algo).openssl_name)) throw PqError(ExitCode::AlgoMismatch, "public key is not " + algo_name(algo));
  MdCtx ctx(EVP_MD_CTX_new());
  OSSL_PARAM params[2];
  size_t n = 0;
  if (!context.empty())
    params[n++] = OSSL_PARAM_construct_octet_string("context-string", const_cast<uint8_t*>(context.data()), context.size());
  params[n] = OSSL_PARAM_construct_end();
  if (!ctx || EVP_DigestVerifyInit_ex(ctx.get(), nullptr, nullptr, nullptr, nullptr, pub.get(), params) != 1) internal("ML-DSA verify init failed");
  const int rc = EVP_DigestVerify(ctx.get(), sig.data(), sig.size(), len ? msg : &kZero, len);
  ERR_clear_error();  // invalid signatures must not leave diagnostics behind
  return rc == 1;
}

}  // namespace pq
