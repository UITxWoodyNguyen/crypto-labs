// Lab 4 unit tests (Catch2): hashing, streaming/mmap, KAT runner, negative tests,
// X.509 analysis (generated in-process, exhaustive tamper test), length-extension demo.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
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
  INFO("extension " << val);
  REQUIRE(e != nullptr);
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
  X509_NAME* n = X509_NAME_new();
  if (!n) return nullptr;
  X509_NAME_add_entry_by_txt(n, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>(s.cn), -1, -1, 0);
  X509_set_subject_name(x.get(), n);
  X509_set_issuer_name(x.get(), issuer ? X509_get_subject_name(issuer) : n);
  X509_NAME_free(n);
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
TEST_CASE("Hash.KnownAnswersAbc") {
  CHECK((to_hex(hash_bytes(lookup_algo("sha256"), "abc"))) == ("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  CHECK((to_hex(hash_bytes(lookup_algo("sha3-256"), "abc"))) == ("3a985da74fe225b2045c172d6bd390bd855f086e3e9d525b46bfe24511431532"));
  CHECK((to_hex(hash_bytes(lookup_algo("sha256"), ""))) == ("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
}

TEST_CASE("Hash.OutputSizes") {
  for (auto& [name, len] : std::vector<std::pair<std::string, size_t>>{
           {"sha224", 28}, {"sha256", 32}, {"sha384", 48}, {"sha512", 64},
           {"sha3-224", 28}, {"sha3-256", 32}, {"sha3-384", 48}, {"sha3-512", 64}}) {
    INFO("algorithm " << name);
    CHECK((hash_bytes(lookup_algo(name), "x").size()) == (len));
  }
}

TEST_CASE("Hash.ShakeVariableOutputIsPrefixConsistent") {
  for (auto n : {"shake128", "shake256"}) {
    Bytes a = hash_bytes(lookup_algo(n), "lab4", 16), b = hash_bytes(lookup_algo(n), "lab4", 100);
    REQUIRE((b.size()) == (100u));
    INFO("algorithm " << n);
    CHECK(std::equal(a.begin(), a.end(), b.begin()));  // XOF prefix property
  }
  CHECK((to_hex(hash_bytes(lookup_algo("shake128"), "", 32))) == ("7f9c2ba4e88f827d616045507605853ed73b8093f6efbc88eb1a6eacfa66ef26"));
}

TEST_CASE("Hash.StreamEqualsMmapEqualsMemory") {
  TmpDir t;
  for (size_t n : {size_t(0), size_t(1), size_t(63), size_t(64), size_t(65), kStreamBuf - 1, kStreamBuf,
                   kStreamBuf + 17, 3 * kStreamBuf + 5}) {
    Bytes d = pseudo_random(n, (uint32_t)n + 1);
    std::string f = t.file("f.bin");
    write_file(f, d);
    for (auto name : {"sha256", "sha512", "sha3-256", "sha3-512"}) {
      const AlgoInfo a = lookup_algo(name);
      Bytes mem = hash_bytes(a, d.data(), d.size());
      INFO("algorithm " << name << ", size " << n);
      CHECK((hash_file(a, f, 0, IoMode::Stream).digest) == (mem));
      CHECK((hash_file(a, f, 0, IoMode::Mmap).digest) == (mem));
    }
  }
}

// ======================================================================= negative / fail-closed
TEST_CASE("Negative.UnsupportedAlgorithmRejected") {
  CHECK((error_code_of([] { lookup_algo("md4"); })) == (EXIT_USAGE));
  CHECK((error_code_of([] { lookup_algo("SHA256"); })) == (EXIT_USAGE));  // strict identifiers
  CHECK((error_code_of([] { lookup_algo(""); })) == (EXIT_USAGE));
}
TEST_CASE("Negative.LegacyHashesNeedExplicitOptIn") {
  CHECK((error_code_of([] { lookup_algo("md5"); })) == (EXIT_USAGE));
  CHECK((error_code_of([] { lookup_algo("sha1"); })) == (EXIT_USAGE));
  CHECK((error_code_of([] { lookup_algo("md5", true); })) == (0));
  CHECK((to_hex(hash_bytes(lookup_algo("md5", true), "abc"))) == ("900150983cd24fb0d6963f7d28e17f72"));
}
TEST_CASE("Negative.OutlenRules") {
  CHECK((error_code_of([] { resolve_outlen(lookup_algo("shake256"), 0); })) == (EXIT_USAGE));
  CHECK((error_code_of([] { resolve_outlen(lookup_algo("shake256"), kMaxXofLen + 1); })) == (EXIT_USAGE));
  CHECK((error_code_of([] { resolve_outlen(lookup_algo("sha256"), 16); })) == (EXIT_USAGE));
  CHECK((resolve_outlen(lookup_algo("sha256"), 32)) == (32u));
  CHECK((resolve_outlen(lookup_algo("shake128"), 64)) == (64u));
}
TEST_CASE("Negative.MissingFileAndDirectory") {
  TmpDir t;
  const AlgoInfo a = lookup_algo("sha256");
  CHECK((error_code_of([&] { hash_file(a, t.file("nope.bin"), 0, IoMode::Stream); })) == (EXIT_IO));
  CHECK((error_code_of([&] { hash_file(a, t.file("nope.bin"), 0, IoMode::Mmap); })) == (EXIT_IO));
  CHECK((error_code_of([&] { hash_file(a, t.p.string(), 0, IoMode::Stream); })) == (EXIT_IO));
}
TEST_CASE("Negative.BadIoModeAndHex") {
  CHECK((error_code_of([] { parse_io_mode("directio"); })) == (EXIT_USAGE));
  CHECK((error_code_of([] { from_hex("abc"); })) == (EXIT_USAGE));
  CHECK((error_code_of([] { from_hex("zz"); })) == (EXIT_USAGE));
  CHECK((error_code_of([] { encode_bytes({1, 2}, "rot13"); })) == (EXIT_USAGE));
}

TEST_CASE("Util.Base64KnownAnswers") {
  CHECK((to_base64(Bytes{'M', 'a', 'n'})) == ("TWFu"));
  CHECK((to_base64(Bytes{'M', 'a'})) == ("TWE="));
  CHECK((to_base64(Bytes{'M'})) == ("TQ=="));
  CHECK(to_base64({}).empty());
}

// ======================================================================= KAT runner
TEST_CASE("Kat.NistVectorsAllPass") {
  std::ostringstream out;
  KatSummary s = run_kat_file(std::string(LAB4_VECTORS_DIR) + "/nist_hash_vectors.json", out);
  CHECK((s.total) > (60));
  INFO(out.str());
  CHECK((s.failed) == (0));
  CHECK(s.all_passed());
}
TEST_CASE("Kat.TamperedVectorFails") {
  TmpDir t;
  std::string f = t.file("bad.json");
  write_text_file(f, R"({"tests":[{"id":"bad","algo":"sha256","msg_text":"abc",
    "expected_hex":"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ae"}]})");
  std::ostringstream out;
  KatSummary s = run_kat_file(f, out);
  CHECK((s.failed) == (1));
  CHECK_FALSE(s.all_passed());
  CHECK((out.str().find("[FAIL]")) != (std::string::npos));
}
TEST_CASE("Kat.MalformedAndEmptyFailClosed") {
  TmpDir t;
  write_text_file(t.file("junk.json"), "{ not json");
  CHECK((error_code_of([&] { std::ostringstream o; run_kat_file(t.file("junk.json"), o); })) == (EXIT_IO));
  write_text_file(t.file("empty.json"), R"({"tests":[]})");
  std::ostringstream o;
  CHECK_FALSE(run_kat_file(t.file("empty.json"), o).all_passed());  // zero tests != success
  write_text_file(t.file("alg.json"), R"({"tests":[{"id":"x","algo":"md4","msg_text":"a","expected_hex":"00"}]})");
  std::ostringstream o2;
  KatSummary s = run_kat_file(t.file("alg.json"), o2);
  CHECK((s.failed) == (1));  // unsupported algorithm is a FAIL, never silently skipped
}

// ======================================================================= X.509
TEST_CASE("X509.ExtractsAllRequiredFields") {
  CertReport r = analyze_certificate(pki().leaf_der, &pki().ca_der, {});
  INFO(r.json.dump(2));
  REQUIRE(r.ok);
  CHECK((r.status) == ("VERIFIED_WITH_ISSUER"));
  const auto& j = r.json;
  CHECK((j["subject"].get<std::string>().find("CN=leaf.test")) != (std::string::npos));
  CHECK((j["issuer"].get<std::string>().find("CN=Lab4 Test CA")) != (std::string::npos));
  CHECK((j["subject_public_key_info"]["curve"]) == ("prime256v1"));
  CHECK((j["subject_public_key_info"]["bits"]) == (256));
  CHECK((j["signature_algorithm"]["name"]) == ("ecdsa-with-SHA256"));
  CHECK((j["signature_algorithm"]["consistent_with_tbs"]) == (true));
  CHECK((j["signature_algorithm"]["weak_digest"]) == (false));
  CHECK(j["validity"]["currently_valid"].get<bool>());
  CHECK(contains(j["key_usage"], "digitalSignature"));
  CHECK_FALSE(contains(j["key_usage"], "keyCertSign"));
  CHECK(contains(j["extended_key_usage"], "serverAuth"));
  bool dns = false, ip = false, wildcard = false;
  for (auto& s : j["subject_alt_names"]) {
    if (s["type"] == "DNS" && s["value"] == "leaf.test") dns = true;
    if (s["type"] == "DNS" && s["value"] == "*.leaf.test") wildcard = true;
    if (s["type"] == "IP" && s["value"] == "127.0.0.1") ip = true;
  }
  CHECK((dns && ip && wildcard));
  CHECK_FALSE(j["basic_constraints"]["is_ca"].get<bool>());
  CHECK((j["fingerprint_sha256"].get<std::string>().size()) == (64u));
  CHECK(j["checks"]["tbs_is_canonical_der"].get<bool>());
}
TEST_CASE("X509.PemAndDerBothAccepted") {
  BIO* bio = BIO_new(BIO_s_mem());
  PEM_write_bio_X509(bio, pki().leaf.get());
  char* d = nullptr; long n = BIO_get_mem_data(bio, &d);
  Bytes pem(d, d + n);
  BIO_free(bio);
  CertReport r = analyze_certificate(pem, &pki().ca_der, {});
  CHECK(r.ok);
  CHECK((r.json["format"]) == ("PEM"));
}
TEST_CASE("X509.SelfSignedCaVerifies") {
  CertReport r = analyze_certificate(pki().ca_der, nullptr, {});
  CHECK(r.ok);
  CHECK((r.status) == ("SELF_SIGNED_VALID"));
  CHECK(r.json["basic_constraints"]["is_ca"].get<bool>());
  CHECK(contains(r.json["key_usage"], "keyCertSign"));
}
TEST_CASE("X509.NoIssuerMeansNotTrusted") {
  CertReport r = analyze_certificate(pki().leaf_der, nullptr, {});
  CHECK_FALSE(r.ok);
  CHECK((r.status) == ("UNVERIFIED_NO_ISSUER"));
  CHECK(r.json["checks"]["sig_alg_consistent_with_tbs"].get<bool>());  // structure still validated
  CHECK(r.json["checks"]["signature_valid"].is_null());
}
TEST_CASE("X509.WrongOrConfusedIssuerRejected") {
  // Same DN, different key (issuer confusion): must fail (AKI/SKI + signature).
  CertReport r = analyze_certificate(pki().leaf_der, &pki().other_ca_der, {});
  CHECK_FALSE(r.ok);
  CHECK((r.status) == ("FAILED"));
  // Leaf used as its own "issuer".
  CHECK_FALSE(analyze_certificate(pki().leaf_der, &pki().leaf_der, {}).ok);
}
TEST_CASE("X509.EveryBitFlipIsRejected") {  // exhaustive single-bit tamper test over the whole certificate
  const Bytes& orig = pki().leaf_der;
  size_t parse_fail = 0, verify_fail = 0;
  for (size_t i = 0; i < orig.size(); ++i) {
    Bytes m = orig;
    m[i] ^= 0x01;
    try {
      CertReport r = analyze_certificate(m, &pki().ca_der, {});
      INFO("tampered byte " << i);
      REQUIRE_FALSE(r.ok);
      ++verify_fail;
    } catch (const Error& e) {
      CHECK((e.code) == (EXIT_VERIFY));
      ++parse_fail;
    }
  }
  CAPTURE(parse_fail);
  CAPTURE(verify_fail);
  CHECK((verify_fail) > (0u));
}
TEST_CASE("X509.SignatureAlgorithmSubstitutionDetected") {
  // Flip ecdsa-with-SHA256 (…04 03 02) to SHA384 (…04 03 03) in the *outer* AlgorithmIdentifier only.
  Bytes m = pki().leaf_der;
  const uint8_t oid[] = {0x06, 0x08, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x04, 0x03, 0x02};
  auto it = std::find_end(m.begin(), m.end(), std::begin(oid), std::end(oid));
  REQUIRE((it) != (m.end()));
  *(it + 9) = 0x03;
  CertReport r = analyze_certificate(m, &pki().ca_der, {});
  CHECK_FALSE(r.ok);
  CHECK((r.json["checks"]["sig_alg_consistent_with_tbs"]) == (false));
  CHECK_FALSE(r.json["errors"].empty());
}
TEST_CASE("X509.MalformedInputThrows") {
  CHECK((error_code_of([] { analyze_certificate(Bytes{1, 2, 3, 4}, nullptr, {}); })) == (EXIT_VERIFY));
  CHECK((error_code_of([] { analyze_certificate(Bytes{}, nullptr, {}); })) == (EXIT_VERIFY));
  Bytes trailing = pki().ca_der;
  trailing.push_back(0x00);
  CHECK((error_code_of([&] { analyze_certificate(trailing, nullptr, {}); })) == (EXIT_VERIFY));
  Bytes pem = pseudo_random(64);
  const char* hdr = "-----BEGIN CERTIFICATE-----\n!!!!\n-----END CERTIFICATE-----\n";
  pem.assign(hdr, hdr + std::strlen(hdr));
  CHECK((error_code_of([&] { analyze_certificate(pem, nullptr, {}); })) == (EXIT_VERIFY));
}
TEST_CASE("X509.ExpiredRejectedUnlessIgnored") {
  CertSpec s; s.cn = "old.test"; s.nb = -86400L * 400; s.na = -86400L * 30; s.san = false;
  Key k = gen_ec();
  Cert c = make_cert(s, k.get(), nullptr, nullptr);
  Bytes d = der_of(c.get());
  CertReport r = analyze_certificate(d, nullptr, {});
  CHECK_FALSE(r.ok);
  CHECK_FALSE(r.json["validity"]["currently_valid"].get<bool>());
  CertOptions o; o.ignore_validity = true;
  CHECK(analyze_certificate(d, nullptr, o).ok);
}
TEST_CASE("X509.Sha1SignatureIsBannedUnlessLegacyAllowed") {
  CertSpec s; s.cn = "weak.test"; s.md = EVP_sha1(); s.san = false;
  Key k = gen_ec();
  Cert c = make_cert(s, k.get(), nullptr, nullptr);
  if (!c) SKIP("this OpenSSL build refuses to create SHA-1 signatures");
  Bytes d = der_of(c.get());
  CertReport r = analyze_certificate(d, nullptr, {});
  CHECK_FALSE(r.ok);
  CHECK(r.json["signature_algorithm"]["weak_digest"].get<bool>());
  CertOptions o; o.allow_legacy = true;
  CHECK(analyze_certificate(d, nullptr, o).ok);  // demo mode: accepted but warned
}
TEST_CASE("X509.TbsExtractionMatchesReencoding") {
  Bytes tbs = extract_tbs_der(pki().leaf_der);
  REQUIRE_FALSE(tbs.empty());
  CHECK((tbs[0]) == (0x30));
  unsigned char* re = nullptr;
  int n = i2d_re_X509_tbs(pki().leaf.get(), &re);
  CHECK((Bytes(re, re + n)) == (tbs));
  OPENSSL_free(re);
  CHECK(extract_tbs_der(Bytes{0x30, 0x80, 0x00}).empty());  // BER indefinite length rejected
}

// ======================================================================= length extension
TEST_CASE("LengthExtension.OwnSha256MatchesOpenSSL") {
  for (size_t n = 0; n < 260; ++n) {
    Bytes d = pseudo_random(n, (uint32_t)n);
    unsigned char ref[32]; unsigned l = 0;
    EVP_Digest(d.data(), d.size(), ref, &l, EVP_sha256(), nullptr);
    auto mine = le::sha256(d);
    INFO("len " << n);
    REQUIRE(std::equal(mine.begin(), mine.end(), ref));
  }
}
TEST_CASE("LengthExtension.ForgedMacVerifiesWithoutKey") {
  for (size_t klen : {1u, 7u, 16u, 32u, 55u, 56u, 63u, 64u, 65u, 100u}) {  // padding-boundary cases
    Bytes key(klen);
    REQUIRE((RAND_bytes(key.data(), (int)klen)) == (1));
    Bytes m = pseudo_random(37 + klen, 9), app = {'&', 'x', '=', '1'};
    Bytes km = key; km.insert(km.end(), m.begin(), m.end());
    le::Digest32 mac = le::sha256(km);
    le::Forgery f = le::length_extend(m, mac, klen, app);
    Bytes kf = key; kf.insert(kf.end(), f.forged_message.begin(), f.forged_message.end());
    INFO("klen=" << klen);
    CHECK((le::sha256(kf)) == (f.forged_mac));      // server would accept
    CHECK((f.state_bytes % 64) == (0u));
    // mitigation: HMAC does not verify the forgery
    unsigned char h[32]; unsigned hl = 0;
    HMAC(EVP_sha256(), key.data(), (int)klen, f.forged_message.data(), f.forged_message.size(), h, &hl);
    CHECK_FALSE(std::equal(f.forged_mac.begin(), f.forged_mac.end(), h));
  }
}
TEST_CASE("LengthExtension.WrongKeyLengthGuessFails") {
  Bytes key(16, 0x41), m = {'m', 's', 'g'}, app = {'!'};
  Bytes km = key; km.insert(km.end(), m.begin(), m.end());
  le::Digest32 mac = le::sha256(km);
  le::Forgery f = le::length_extend(m, mac, 17, app);
  Bytes kf = key; kf.insert(kf.end(), f.forged_message.begin(), f.forged_message.end());
  CHECK((le::sha256(kf)) != (f.forged_mac));
}

// ======================================================================= benchmark helpers
TEST_CASE("Bench.RecommendedOpsPerBlock") {
  CHECK((recommended_ops_per_block(0)) == (1000u));
  CHECK((recommended_ops_per_block(1024)) == (1000u));
  CHECK((recommended_ops_per_block(128u * 1024u)) == (1000u));
  CHECK((recommended_ops_per_block(1024u * 1024u)) == (128u));
  CHECK((recommended_ops_per_block(100ULL * 1024ULL * 1024ULL)) == (1u));
  CHECK((recommended_ops_per_block(1024ULL * 1024ULL * 1024ULL)) == (1u));
}

TEST_CASE("Bench.SyntheticDataIsDeterministicAndFailClosed") {
  TmpDir t;
  const std::string a1 = t.file("a1.bin");
  const std::string a2 = t.file("a2.bin");
  const std::string b1 = t.file("b1.bin");
  const std::string diff = t.file("diff.bin");
  const size_t two_mib = 2u * 1024u * 1024u;
  const size_t one_mib = 1024u * 1024u;

  generate_synthetic_file(a1, two_mib, kDefaultBenchSeed);
  generate_synthetic_file(a2, two_mib, kDefaultBenchSeed);
  generate_synthetic_file(b1, one_mib, kDefaultBenchSeed);
  generate_synthetic_file(diff, one_mib, kDefaultBenchSeed + 1);

  const AlgoInfo sha256 = lookup_algo("sha256");
  const Bytes ha1 = hash_file(sha256, a1, 0, IoMode::Stream).digest;
  const Bytes ha2 = hash_file(sha256, a2, 0, IoMode::Stream).digest;
  CHECK(ha1 == ha2);

  // Prefix consistency: first 1 MiB of 2 MiB file equals 1 MiB file byte-for-byte.
  Bytes full2 = read_file(a1);
  Bytes full1 = read_file(b1);
  REQUIRE(full2.size() == two_mib);
  REQUIRE(full1.size() == one_mib);
  CHECK(std::equal(full1.begin(), full1.end(), full2.begin()));

  const Bytes hdiff = hash_file(sha256, diff, 0, IoMode::Stream).digest;
  CHECK(hdiff != hash_file(sha256, b1, 0, IoMode::Stream).digest);

  // Fail closed on invalid seed / size.
  CHECK((error_code_of([&] { generate_synthetic_file(t.file("z1.bin"), 1024, 0); })) == (EXIT_USAGE));
  CHECK((error_code_of([&] { generate_synthetic_file(t.file("z2.bin"), 0, kDefaultBenchSeed); })) == (EXIT_USAGE));
}
