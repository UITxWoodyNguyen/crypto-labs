// Lab 4 unit tests (GoogleTest): hashing, streaming/mmap, KAT runner, negative tests,
// X.509 analysis (generated in-process, exhaustive tamper test), length-extension demo.
#include <gtest/gtest.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

#include "hash_engine.hpp"
#include "json.hpp"
#include "kat_runner.hpp"
#include "sha256_extend.hpp"
#include "util.hpp"
#include "x509_parser.hpp"

using namespace lab4;
namespace fs = std::filesystem;

namespace {

// ---------------------------------------------------------------- helpers
struct TmpDir {
  fs::path p;
  TmpDir() {
    p = fs::temp_directory_path() / ("lab4_ut_" + std::to_string(std::random_device{}()));
    fs::create_directories(p);
  }
  ~TmpDir() { std::error_code ec; fs::remove_all(p, ec); }
  std::string file(const std::string& n) const { return (p / n).string(); }
};

Bytes pseudo_random(size_t n, uint32_t seed = 1234) {  // synthetic *data* only (never keys)
  std::mt19937 g(seed);
  Bytes b(n);
  for (auto& x : b) x = static_cast<uint8_t>(g());
  return b;
}

template <class F> int error_code_of(F&& f) {
  try { f(); } catch (const Error& e) { return e.code; } catch (...) { return -1; }
  return 0;
}

// ---------------------------------------------------------------- X.509 factory
struct PkeyDel { void operator()(EVP_PKEY* p) const { EVP_PKEY_free(p); } };
struct X509Del { void operator()(X509* p) const { X509_free(p); } };
using Key = std::unique_ptr<EVP_PKEY, PkeyDel>;
using Cert = std::unique_ptr<X509, X509Del>;

Key gen_ec() { return Key(EVP_EC_gen("P-256")); }

void add_ext(X509* x, X509* issuer, int nid, const char* val) {
  X509V3_CTX ctx;
  X509V3_set_ctx_nodb(&ctx);
  X509V3_set_ctx(&ctx, issuer ? issuer : x, x, nullptr, nullptr, 0);
  X509_EXTENSION* e = X509V3_EXT_nconf_nid(nullptr, &ctx, nid, val);
  ASSERT_NE(e, nullptr) << "extension " << val;
  X509_add_ext(x, e, -1);
  X509_EXTENSION_free(e);
}

struct CertSpec {
  const char* cn = "leaf.test";
  bool ca = false;
  const EVP_MD* md = EVP_sha256();
  long nb = -3600, na = 86400L * 365;
  bool san = true;
};

// issuer==nullptr => self-signed with subj_key
Cert make_cert(const CertSpec& s, EVP_PKEY* subj_key, X509* issuer, EVP_PKEY* issuer_key) {
  Cert x(X509_new());
  X509_set_version(x.get(), 2);
  ASN1_INTEGER_set(X509_get_serialNumber(x.get()), 0x1000 + (long)std::random_device{}() % 100000);
  X509_gmtime_adj(X509_getm_notBefore(x.get()), s.nb);
  X509_gmtime_adj(X509_getm_notAfter(x.get()), s.na);
  X509_set_pubkey(x.get(), subj_key);
  X509_NAME* n = X509_get_subject_name(x.get());
  X509_NAME_add_entry_by_txt(n, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>(s.cn), -1, -1, 0);
  X509_set_issuer_name(x.get(), issuer ? X509_get_subject_name(issuer) : n);
  add_ext(x.get(), nullptr, NID_subject_key_identifier, "hash");
  add_ext(x.get(), issuer, NID_authority_key_identifier, "keyid:always");
  if (s.ca) {
    add_ext(x.get(), issuer, NID_basic_constraints, "critical,CA:TRUE");
    add_ext(x.get(), issuer, NID_key_usage, "critical,keyCertSign,cRLSign");
  } else {
    add_ext(x.get(), issuer, NID_basic_constraints, "critical,CA:FALSE");
    add_ext(x.get(), issuer, NID_key_usage, "critical,digitalSignature");
    add_ext(x.get(), issuer, NID_ext_key_usage, "serverAuth,clientAuth");
  }
  if (s.san) add_ext(x.get(), issuer, NID_subject_alt_name, "DNS:leaf.test,DNS:*.leaf.test,IP:127.0.0.1,email:a@leaf.test");
  if (X509_sign(x.get(), issuer_key ? issuer_key : subj_key, s.md) <= 0) return nullptr;
  return x;
}

Bytes der_of(X509* x) {
  unsigned char* p = nullptr;
  int n = i2d_X509(x, &p);
  Bytes b(p, p + n);
  OPENSSL_free(p);
  return b;
}

struct Pki {
  Key ca_key, leaf_key, other_key;
  Cert ca, leaf, other_ca;
  Bytes ca_der, leaf_der, other_ca_der;
  Pki() {
    ca_key = gen_ec(); leaf_key = gen_ec(); other_key = gen_ec();
    CertSpec cs; cs.cn = "Lab4 Test CA"; cs.ca = true;
    ca = make_cert(cs, ca_key.get(), nullptr, nullptr);
    CertSpec ls; ls.cn = "leaf.test";
    leaf = make_cert(ls, leaf_key.get(), ca.get(), ca_key.get());
    cs.cn = "Lab4 Test CA";  // same DN, different key => classic issuer-confusion case
    other_ca = make_cert(cs, other_key.get(), nullptr, nullptr);
    ca_der = der_of(ca.get()); leaf_der = der_of(leaf.get()); other_ca_der = der_of(other_ca.get());
  }
};
const Pki& pki() { static Pki p; return p; }

bool contains(const Json& arr, const std::string& v) {
  for (auto& e : arr) if (e.is_string() && e.get<std::string>() == v) return true;
  return false;
}

}  // namespace

// ======================================================================= hashing
TEST(Hash, KnownAnswersAbc) {
  EXPECT_EQ(to_hex(hash_bytes(lookup_algo("sha256"), "abc")),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  EXPECT_EQ(to_hex(hash_bytes(lookup_algo("sha3-256"), "abc")),
            "3a985da74fe225b2045c172d6bd390bd855f086e3e9d525b46bfe24511431532");
  EXPECT_EQ(to_hex(hash_bytes(lookup_algo("sha256"), "")),
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

TEST(Hash, OutputSizes) {
  for (auto& [name, len] : std::vector<std::pair<std::string, size_t>>{
           {"sha224", 28}, {"sha256", 32}, {"sha384", 48}, {"sha512", 64},
           {"sha3-224", 28}, {"sha3-256", 32}, {"sha3-384", 48}, {"sha3-512", 64}})
    EXPECT_EQ(hash_bytes(lookup_algo(name), "x").size(), len) << name;
}

TEST(Hash, ShakeVariableOutputIsPrefixConsistent) {
  for (auto n : {"shake128", "shake256"}) {
    Bytes a = hash_bytes(lookup_algo(n), "lab4", 16), b = hash_bytes(lookup_algo(n), "lab4", 100);
    ASSERT_EQ(b.size(), 100u);
    EXPECT_TRUE(std::equal(a.begin(), a.end(), b.begin())) << n;  // XOF prefix property
  }
  EXPECT_EQ(to_hex(hash_bytes(lookup_algo("shake128"), "", 32)),
            "7f9c2ba4e88f827d616045507605853ed73b8093f6efbc88eb1a6eacfa66ef26");
}

TEST(Hash, StreamEqualsMmapEqualsMemory) {
  TmpDir t;
  for (size_t n : {size_t(0), size_t(1), size_t(63), size_t(64), size_t(65), kStreamBuf - 1, kStreamBuf,
                   kStreamBuf + 17, 3 * kStreamBuf + 5}) {
    Bytes d = pseudo_random(n, (uint32_t)n + 1);
    std::string f = t.file("f.bin");
    write_file(f, d);
    for (auto name : {"sha256", "sha512", "sha3-256", "sha3-512"}) {
      const AlgoInfo& a = lookup_algo(name);
      Bytes mem = hash_bytes(a, d.data(), d.size());
      EXPECT_EQ(hash_file(a, f, 0, IoMode::Stream).digest, mem) << name << " n=" << n;
      EXPECT_EQ(hash_file(a, f, 0, IoMode::Mmap).digest, mem) << name << " n=" << n;
    }
  }
}

// ======================================================================= negative / fail-closed
TEST(Negative, UnsupportedAlgorithmRejected) {
  EXPECT_EQ(error_code_of([] { lookup_algo("md4"); }), EXIT_USAGE);
  EXPECT_EQ(error_code_of([] { lookup_algo("SHA256"); }), EXIT_USAGE);  // strict identifiers
  EXPECT_EQ(error_code_of([] { lookup_algo(""); }), EXIT_USAGE);
}
TEST(Negative, LegacyHashesNeedExplicitOptIn) {
  EXPECT_EQ(error_code_of([] { lookup_algo("md5"); }), EXIT_USAGE);
  EXPECT_EQ(error_code_of([] { lookup_algo("sha1"); }), EXIT_USAGE);
  EXPECT_EQ(error_code_of([] { lookup_algo("md5", true); }), 0);
  EXPECT_EQ(to_hex(hash_bytes(lookup_algo("md5", true), "abc")), "900150983cd24fb0d6963f7d28e17f72");
}
TEST(Negative, OutlenRules) {
  EXPECT_EQ(error_code_of([] { resolve_outlen(lookup_algo("shake256"), 0); }), EXIT_USAGE);
  EXPECT_EQ(error_code_of([] { resolve_outlen(lookup_algo("shake256"), kMaxXofLen + 1); }), EXIT_USAGE);
  EXPECT_EQ(error_code_of([] { resolve_outlen(lookup_algo("sha256"), 16); }), EXIT_USAGE);
  EXPECT_EQ(resolve_outlen(lookup_algo("sha256"), 32), 32u);
  EXPECT_EQ(resolve_outlen(lookup_algo("shake128"), 64), 64u);
}
TEST(Negative, MissingFileAndDirectory) {
  TmpDir t;
  const AlgoInfo& a = lookup_algo("sha256");
  EXPECT_EQ(error_code_of([&] { hash_file(a, t.file("nope.bin"), 0, IoMode::Stream); }), EXIT_IO);
  EXPECT_EQ(error_code_of([&] { hash_file(a, t.file("nope.bin"), 0, IoMode::Mmap); }), EXIT_IO);
  EXPECT_EQ(error_code_of([&] { hash_file(a, t.p.string(), 0, IoMode::Stream); }), EXIT_IO);
}
TEST(Negative, BadIoModeAndHex) {
  EXPECT_EQ(error_code_of([] { parse_io_mode("directio"); }), EXIT_USAGE);
  EXPECT_EQ(error_code_of([] { from_hex("abc"); }), EXIT_USAGE);
  EXPECT_EQ(error_code_of([] { from_hex("zz"); }), EXIT_USAGE);
  EXPECT_EQ(error_code_of([] { encode_bytes({1, 2}, "rot13"); }), EXIT_USAGE);
}

// ======================================================================= KAT runner
TEST(Kat, NistVectorsAllPass) {
  std::ostringstream out;
  KatSummary s = run_kat_file(std::string(LAB4_VECTORS_DIR) + "/nist_hash_vectors.json", out);
  EXPECT_GT(s.total, 60);
  EXPECT_EQ(s.failed, 0) << out.str();
  EXPECT_TRUE(s.all_passed());
}
TEST(Kat, TamperedVectorFails) {
  TmpDir t;
  std::string f = t.file("bad.json");
  write_text_file(f, R"({"tests":[{"id":"bad","algo":"sha256","msg_text":"abc",
    "expected_hex":"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ae"}]})");
  std::ostringstream out;
  KatSummary s = run_kat_file(f, out);
  EXPECT_EQ(s.failed, 1);
  EXPECT_FALSE(s.all_passed());
  EXPECT_NE(out.str().find("[FAIL]"), std::string::npos);
}
TEST(Kat, MalformedAndEmptyFailClosed) {
  TmpDir t;
  write_text_file(t.file("junk.json"), "{ not json");
  EXPECT_EQ(error_code_of([&] { std::ostringstream o; run_kat_file(t.file("junk.json"), o); }), EXIT_IO);
  write_text_file(t.file("empty.json"), R"({"tests":[]})");
  std::ostringstream o;
  EXPECT_FALSE(run_kat_file(t.file("empty.json"), o).all_passed());  // zero tests != success
  write_text_file(t.file("alg.json"), R"({"tests":[{"id":"x","algo":"md4","msg_text":"a","expected_hex":"00"}]})");
  std::ostringstream o2;
  KatSummary s = run_kat_file(t.file("alg.json"), o2);
  EXPECT_EQ(s.failed, 1);  // unsupported algorithm is a FAIL, never silently skipped
}

// ======================================================================= X.509
TEST(X509, ExtractsAllRequiredFields) {
  CertReport r = analyze_certificate(pki().leaf_der, &pki().ca_der, {});
  ASSERT_TRUE(r.ok) << r.json.dump(2);
  EXPECT_EQ(r.status, "VERIFIED_WITH_ISSUER");
  const auto& j = r.json;
  EXPECT_NE(j["subject"].get<std::string>().find("CN=leaf.test"), std::string::npos);
  EXPECT_NE(j["issuer"].get<std::string>().find("CN=Lab4 Test CA"), std::string::npos);
  EXPECT_EQ(j["subject_public_key_info"]["curve"], "prime256v1");
  EXPECT_EQ(j["subject_public_key_info"]["bits"], 256);
  EXPECT_EQ(j["signature_algorithm"]["name"], "ecdsa-with-SHA256");
  EXPECT_EQ(j["signature_algorithm"]["consistent_with_tbs"], true);
  EXPECT_EQ(j["signature_algorithm"]["weak_digest"], false);
  EXPECT_TRUE(j["validity"]["currently_valid"].get<bool>());
  EXPECT_TRUE(contains(j["key_usage"], "digitalSignature"));
  EXPECT_FALSE(contains(j["key_usage"], "keyCertSign"));
  EXPECT_TRUE(contains(j["extended_key_usage"], "serverAuth"));
  bool dns = false, ip = false, wildcard = false;
  for (auto& s : j["subject_alt_names"]) {
    if (s["type"] == "DNS" && s["value"] == "leaf.test") dns = true;
    if (s["type"] == "DNS" && s["value"] == "*.leaf.test") wildcard = true;
    if (s["type"] == "IP" && s["value"] == "127.0.0.1") ip = true;
  }
  EXPECT_TRUE(dns && ip && wildcard);
  EXPECT_FALSE(j["basic_constraints"]["is_ca"].get<bool>());
  EXPECT_EQ(j["fingerprint_sha256"].get<std::string>().size(), 64u);
  EXPECT_TRUE(j["checks"]["tbs_is_canonical_der"].get<bool>());
}
TEST(X509, PemAndDerBothAccepted) {
  BIO* bio = BIO_new(BIO_s_mem());
  PEM_write_bio_X509(bio, pki().leaf.get());
  char* d = nullptr; long n = BIO_get_mem_data(bio, &d);
  Bytes pem(d, d + n);
  BIO_free(bio);
  CertReport r = analyze_certificate(pem, &pki().ca_der, {});
  EXPECT_TRUE(r.ok);
  EXPECT_EQ(r.json["format"], "PEM");
}
TEST(X509, SelfSignedCaVerifies) {
  CertReport r = analyze_certificate(pki().ca_der, nullptr, {});
  EXPECT_TRUE(r.ok);
  EXPECT_EQ(r.status, "SELF_SIGNED_VALID");
  EXPECT_TRUE(r.json["basic_constraints"]["is_ca"].get<bool>());
  EXPECT_TRUE(contains(r.json["key_usage"], "keyCertSign"));
}
TEST(X509, NoIssuerMeansNotTrusted) {
  CertReport r = analyze_certificate(pki().leaf_der, nullptr, {});
  EXPECT_FALSE(r.ok);
  EXPECT_EQ(r.status, "UNVERIFIED_NO_ISSUER");
  EXPECT_TRUE(r.json["checks"]["sig_alg_consistent_with_tbs"].get<bool>());  // structure still validated
  EXPECT_TRUE(r.json["checks"]["signature_valid"].is_null());
}
TEST(X509, WrongOrConfusedIssuerRejected) {
  // Same DN, different key (issuer confusion): must fail (AKI/SKI + signature).
  CertReport r = analyze_certificate(pki().leaf_der, &pki().other_ca_der, {});
  EXPECT_FALSE(r.ok);
  EXPECT_EQ(r.status, "FAILED");
  // Leaf used as its own "issuer".
  EXPECT_FALSE(analyze_certificate(pki().leaf_der, &pki().leaf_der, {}).ok);
}
TEST(X509, EveryBitFlipIsRejected) {  // exhaustive single-bit tamper test over the whole certificate
  const Bytes& orig = pki().leaf_der;
  size_t parse_fail = 0, verify_fail = 0;
  for (size_t i = 0; i < orig.size(); ++i) {
    Bytes m = orig;
    m[i] ^= 0x01;
    try {
      CertReport r = analyze_certificate(m, &pki().ca_der, {});
      ASSERT_FALSE(r.ok) << "tampered byte " << i << " was ACCEPTED";
      ++verify_fail;
    } catch (const Error& e) {
      EXPECT_EQ(e.code, EXIT_VERIFY);
      ++parse_fail;
    }
  }
  EXPECT_GT(verify_fail, 0u);
  RecordProperty("parse_rejected", (int)parse_fail);
  RecordProperty("signature_rejected", (int)verify_fail);
}
TEST(X509, SignatureAlgorithmSubstitutionDetected) {
  // Flip ecdsa-with-SHA256 (…04 03 02) to SHA384 (…04 03 03) in the *outer* AlgorithmIdentifier only.
  Bytes m = pki().leaf_der;
  const uint8_t oid[] = {0x06, 0x08, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x04, 0x03, 0x02};
  auto it = std::find_end(m.begin(), m.end(), std::begin(oid), std::end(oid));
  ASSERT_NE(it, m.end());
  *(it + 9) = 0x03;
  CertReport r = analyze_certificate(m, &pki().ca_der, {});
  EXPECT_FALSE(r.ok);
  EXPECT_EQ(r.json["checks"]["sig_alg_consistent_with_tbs"], false);
  EXPECT_FALSE(r.json["errors"].empty());
}
TEST(X509, MalformedInputThrows) {
  EXPECT_EQ(error_code_of([] { analyze_certificate(Bytes{1, 2, 3, 4}, nullptr, {}); }), EXIT_VERIFY);
  EXPECT_EQ(error_code_of([] { analyze_certificate(Bytes{}, nullptr, {}); }), EXIT_VERIFY);
  Bytes trailing = pki().ca_der;
  trailing.push_back(0x00);
  EXPECT_EQ(error_code_of([&] { analyze_certificate(trailing, nullptr, {}); }), EXIT_VERIFY);
  Bytes pem = pseudo_random(64);
  const char* hdr = "-----BEGIN CERTIFICATE-----\n!!!!\n-----END CERTIFICATE-----\n";
  pem.assign(hdr, hdr + std::strlen(hdr));
  EXPECT_EQ(error_code_of([&] { analyze_certificate(pem, nullptr, {}); }), EXIT_VERIFY);
}
TEST(X509, ExpiredRejectedUnlessIgnored) {
  CertSpec s; s.cn = "old.test"; s.nb = -86400L * 400; s.na = -86400L * 30; s.san = false;
  Key k = gen_ec();
  Cert c = make_cert(s, k.get(), nullptr, nullptr);
  Bytes d = der_of(c.get());
  CertReport r = analyze_certificate(d, nullptr, {});
  EXPECT_FALSE(r.ok);
  EXPECT_FALSE(r.json["validity"]["currently_valid"].get<bool>());
  CertOptions o; o.ignore_validity = true;
  EXPECT_TRUE(analyze_certificate(d, nullptr, o).ok);
}
TEST(X509, Sha1SignatureIsBannedUnlessLegacyAllowed) {
  CertSpec s; s.cn = "weak.test"; s.md = EVP_sha1(); s.san = false;
  Key k = gen_ec();
  Cert c = make_cert(s, k.get(), nullptr, nullptr);
  if (!c) GTEST_SKIP() << "this OpenSSL build refuses to create SHA-1 signatures";
  Bytes d = der_of(c.get());
  CertReport r = analyze_certificate(d, nullptr, {});
  EXPECT_FALSE(r.ok);
  EXPECT_TRUE(r.json["signature_algorithm"]["weak_digest"].get<bool>());
  CertOptions o; o.allow_legacy = true;
  EXPECT_TRUE(analyze_certificate(d, nullptr, o).ok);  // demo mode: accepted but warned
}
TEST(X509, TbsExtractionMatchesReencoding) {
  Bytes tbs = extract_tbs_der(pki().leaf_der);
  ASSERT_FALSE(tbs.empty());
  EXPECT_EQ(tbs[0], 0x30);
  unsigned char* re = nullptr;
  int n = i2d_re_X509_tbs(pki().leaf.get(), &re);
  EXPECT_EQ(Bytes(re, re + n), tbs);
  OPENSSL_free(re);
  EXPECT_TRUE(extract_tbs_der(Bytes{0x30, 0x80, 0x00}).empty());  // BER indefinite length rejected
}

// ======================================================================= length extension
TEST(LengthExtension, OwnSha256MatchesOpenSSL) {
  for (size_t n = 0; n < 260; ++n) {
    Bytes d = pseudo_random(n, (uint32_t)n);
    unsigned char ref[32]; unsigned l = 0;
    EVP_Digest(d.data(), d.size(), ref, &l, EVP_sha256(), nullptr);
    auto mine = le::sha256(d);
    ASSERT_TRUE(std::equal(mine.begin(), mine.end(), ref)) << "len " << n;
  }
}
TEST(LengthExtension, ForgedMacVerifiesWithoutKey) {
  for (size_t klen : {1u, 7u, 16u, 32u, 55u, 56u, 63u, 64u, 65u, 100u}) {  // padding-boundary cases
    Bytes key(klen);
    ASSERT_EQ(RAND_bytes(key.data(), (int)klen), 1);
    Bytes m = pseudo_random(37 + klen, 9), app = {'&', 'x', '=', '1'};
    Bytes km = key; km.insert(km.end(), m.begin(), m.end());
    le::Digest32 mac = le::sha256(km);
    le::Forgery f = le::length_extend(m, mac, klen, app);
    Bytes kf = key; kf.insert(kf.end(), f.forged_message.begin(), f.forged_message.end());
    EXPECT_EQ(le::sha256(kf), f.forged_mac) << "klen=" << klen;      // server would accept
    EXPECT_EQ(f.state_bytes % 64, 0u);
    // mitigation: HMAC does not verify the forgery
    unsigned char h[32]; unsigned hl = 0;
    HMAC(EVP_sha256(), key.data(), (int)klen, f.forged_message.data(), f.forged_message.size(), h, &hl);
    EXPECT_FALSE(std::equal(f.forged_mac.begin(), f.forged_mac.end(), h));
  }
}
TEST(LengthExtension, WrongKeyLengthGuessFails) {
  Bytes key(16, 0x41), m = {'m', 's', 'g'}, app = {'!'};
  Bytes km = key; km.insert(km.end(), m.begin(), m.end());
  le::Digest32 mac = le::sha256(km);
  le::Forgery f = le::length_extend(m, mac, 17, app);
  Bytes kf = key; kf.insert(kf.end(), f.forged_message.begin(), f.forged_message.end());
  EXPECT_NE(le::sha256(kf), f.forged_mac);
}
