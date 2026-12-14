// Lab 6 unit tests (Catch2 v3). Run with:  ctest --output-on-failure   (or ./pq_tests)
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <random>
#include <sstream>

#include "pq/cert.hpp"
#include "pq/cli.hpp"
#include "pq/common.hpp"
#include "pq/dsa.hpp"
#include "pq/encoding.hpp"
#include "pq/formula_mlkem.hpp"
#include "pq/json.hpp"
#include "pq/kat.hpp"
#include "pq/kem.hpp"
#include "pq/keys.hpp"

using namespace std;
using namespace pq;
namespace fs = filesystem;

namespace {

const Algo kDsa[] = {Algo::MlDsa44, Algo::MlDsa65, Algo::MlDsa87};
const Algo kKem[] = {Algo::MlKem512, Algo::MlKem768, Algo::MlKem1024};

const PKey& key_for(Algo a, int slot = 0) {  // cache: keygen is cheap but PEM/DER round trips reuse them
  static map<pair<int, int>, PKey> cache;
  const auto id = make_pair(static_cast<int>(a), slot);
  auto it = cache.find(id);
  if (it == cache.end()) it = cache.emplace(id, generate_key(a)).first;
  return it->second;
}

Bytes bytes_of(const string& s) { return Bytes(s.begin(), s.end()); }

template <class F>
ExitCode code_of(F&& f) {
  try { f(); } catch (const PqError& e) { return e.code(); }
  return ExitCode::Ok;
}

struct TempDir {
  fs::path p;
  TempDir() {
    random_device rd;  // scratch-dir naming only
    p = fs::temp_directory_path() / ("pq_lab6_" + to_string(rd()) + "_" + to_string(rd()));
    fs::create_directories(p);
  }
  ~TempDir() { error_code ec; fs::remove_all(p, ec); }
  string file(const string& n) const { return (p / n).u8string(); }
};

struct R { int code; string out, err; };
R cli(const vector<string>& a) {
  ostringstream o, e;
  const int c = run_cli(a, o, e);
  return {c, o.str(), e.str()};
}

}  // namespace

// ================================================================ parameters / keys ===============
TEST_CASE("parameter table matches the sizes produced by OpenSSL", "[params]") {
  require_pq_support();
  for (Algo a : all_algos()) {
    INFO(algo_name(a));
    const PKey& k = key_for(a);
    REQUIRE(raw_public_key(k).size() == info(a).public_key);
    REQUIRE(raw_private_key(k).size() == info(a).secret_key);
    if (is_signature(a)) REQUIRE(dsa_sign(k, a, bytes_of("x")).size() == info(a).output);
    else REQUIRE(kem_encapsulate(k, a).ciphertext.size() == info(a).output);
  }
}

TEST_CASE("key files round-trip in PEM and DER", "[keys]") {
  for (Algo a : all_algos()) {
    const PKey& k = key_for(a);
    for (KeyFormat f : {KeyFormat::Pem, KeyFormat::Der}) {
      const PKey pub = load_public_key(encode_public_key(k, f), KeyFormat::Auto, a);
      const PKey priv = load_private_key(encode_private_key(k, f), KeyFormat::Auto, a);
      REQUIRE(public_key_fingerprint(pub) == public_key_fingerprint(k));
      REQUIRE(raw_public_key(priv) == raw_public_key(k));
    }
  }
}

TEST_CASE("malformed / corrupted / mismatching key material fails closed", "[keys][negative]") {
  const Algo a = Algo::MlDsa44;
  const PKey& k = key_for(a);
  const Bytes pem = encode_public_key(k, KeyFormat::Pem), priv_pem = encode_private_key(k, KeyFormat::Pem);
  auto load_pub = [&](const Bytes& b) { load_public_key(b, KeyFormat::Auto, a); };
  REQUIRE(code_of([&] { load_pub(Bytes{}); }) == ExitCode::BadKey);
  REQUIRE(code_of([&] { load_pub(bytes_of("not a key")); }) == ExitCode::BadKey);
  REQUIRE(code_of([&] { load_pub(Bytes(pem.begin(), pem.begin() + 80)); }) == ExitCode::BadKey);   // truncated PEM
  REQUIRE(code_of([&] { load_pub(Bytes(64, 0x30)); }) == ExitCode::BadKey);                         // garbage DER
  string wrong_label(pem.begin(), pem.end());
  wrong_label.replace(wrong_label.find("PUBLIC KEY"), 10, "FOOBAR KEY");
  REQUIRE(code_of([&] { load_pub(bytes_of(wrong_label)); }) == ExitCode::BadKey);
  REQUIRE(code_of([&] { load_pub(priv_pem); }) == ExitCode::BadKey);                                // private where public expected
  REQUIRE(code_of([&] { load_private_key(pem, KeyFormat::Auto, a); }) == ExitCode::BadKey);
  REQUIRE(code_of([&] { load_private_key(Bytes(priv_pem.begin(), priv_pem.begin() + 90), KeyFormat::Auto, a); }) == ExitCode::BadKey);
  Bytes der = encode_public_key(k, KeyFormat::Der);
  der.resize(der.size() - 7);                                                                       // truncated DER
  REQUIRE(code_of([&] { load_public_key(der, KeyFormat::Der, a); }) == ExitCode::BadKey);
  // other parameter set / other kind of key
  REQUIRE(code_of([&] { load_public_key(encode_public_key(key_for(Algo::MlDsa65), KeyFormat::Pem), KeyFormat::Auto, Algo::MlDsa44); }) == ExitCode::AlgoMismatch);
  REQUIRE(code_of([&] { load_public_key(encode_public_key(key_for(Algo::MlKem512), KeyFormat::Pem), KeyFormat::Auto, Algo::MlDsa44); }) == ExitCode::AlgoMismatch);
  REQUIRE(code_of([&] { load_private_key(encode_private_key(key_for(Algo::MlDsa44), KeyFormat::Pem), KeyFormat::Auto, Algo::MlKem512); }) == ExitCode::AlgoMismatch);
  REQUIRE(code_of([&] { parse_algo("mldsa-99"); }) == ExitCode::Unsupported);
  REQUIRE(code_of([&] { import_public_raw(a, Bytes(100, 1)); }) == ExitCode::BadKey);
}

// ================================================================ ML-DSA ==========================
TEST_CASE("ML-DSA sign/verify for every parameter set", "[dsa]") {
  const Bytes big(1 << 20, 0x5A);
  for (Algo a : kDsa) {
    INFO(algo_name(a));
    const PKey& k = key_for(a);
    for (const Bytes& m : {Bytes{}, bytes_of("hello PQ world"), big}) REQUIRE(dsa_verify(k, a, m, dsa_sign(k, a, m)));
  }
}

TEST_CASE("ML-DSA: hedged signing is randomised, deterministic signing is not; contexts bind", "[dsa]") {
  const Algo a = Algo::MlDsa44;
  const PKey& k = key_for(a);
  const Bytes m = bytes_of("determinism");
  const Bytes s1 = dsa_sign(k, a, m), s2 = dsa_sign(k, a, m);
  REQUIRE(s1 != s2);
  REQUIRE(dsa_verify(k, a, m, s1));
  REQUIRE(dsa_verify(k, a, m, s2));
  SignOptions det;
  det.deterministic = true;
  REQUIRE(dsa_sign(k, a, m, det) == dsa_sign(k, a, m, det));
  SignOptions ctx;
  ctx.context = bytes_of("app-1");
  const Bytes sc = dsa_sign(k, a, m, ctx);
  REQUIRE(dsa_verify(k, a, m, sc, ctx.context));
  REQUIRE_FALSE(dsa_verify(k, a, m, sc, bytes_of("app-2")));
  REQUIRE_FALSE(dsa_verify(k, a, m, sc));  // empty context != "app-1"
  ctx.context.assign(256, 'x');
  REQUIRE(code_of([&] { dsa_sign(k, a, m, ctx); }) == ExitCode::BadContext);
}

TEST_CASE("ML-DSA negative tests: message, signature, public key, wrong key, wrong algorithm", "[dsa][negative]") {
  const Bytes msg = bytes_of("pay Alice 10 EUR");
  for (Algo a : kDsa) {
    INFO(algo_name(a));
    const PKey& k = key_for(a);
    const Bytes sig = dsa_sign(k, a, msg);
    REQUIRE(dsa_verify(k, a, msg, sig));
    Bytes m2 = msg; m2[0] ^= 1;
    REQUIRE_FALSE(dsa_verify(k, a, m2, sig));                                   // modified message
    for (size_t pos : {size_t{0}, sig.size() / 2, sig.size() - 1}) {            // modified signature
      Bytes s2 = sig; s2[pos] ^= 0x01;
      REQUIRE_FALSE(dsa_verify(k, a, msg, s2));
    }
    Bytes pk = raw_public_key(k);                                               // modified public key
    pk[pk.size() / 2] ^= 0x04;
    REQUIRE_FALSE(dsa_verify(import_public_raw(a, pk), a, msg, sig));
    REQUIRE_FALSE(dsa_verify(key_for(a, 1), a, msg, sig));                      // wrong key (other key pair)
    REQUIRE(code_of([&] { dsa_verify(k, a, msg, Bytes(sig.begin(), sig.end() - 1)); }) == ExitCode::BadSignature);  // truncated
    Bytes longer;
    longer.reserve(sig.size() + 1);
    longer.insert(longer.end(), sig.begin(), sig.end());
    longer.push_back(0);
    REQUIRE(code_of([&] { dsa_verify(k, a, msg, longer); }) == ExitCode::BadSignature);
    REQUIRE(code_of([&] { dsa_verify(k, a, msg, Bytes(sig.size(), 0)); }) == ExitCode::Ok);                         // all-zero: invalid, not an error
    REQUIRE_FALSE(dsa_verify(k, a, msg, Bytes(sig.size(), 0)));
  }
  // wrong algorithm identifiers
  REQUIRE(code_of([&] { dsa_verify(key_for(Algo::MlDsa44), Algo::MlDsa65, msg, Bytes(info(Algo::MlDsa65).output, 0)); }) == ExitCode::AlgoMismatch);
  REQUIRE(code_of([&] { dsa_sign(key_for(Algo::MlKem512), Algo::MlKem512, msg); }) == ExitCode::AlgoMismatch);   // a KEM cannot sign
  REQUIRE(code_of([&] { dsa_sign(key_for(Algo::MlDsa44), Algo::MlDsa65, msg); }) == ExitCode::AlgoMismatch);
}

// ================================================================ ML-KEM ==========================
TEST_CASE("ML-KEM encaps/decaps for every parameter set", "[kem]") {
  for (Algo a : kKem) {
    INFO(algo_name(a));
    const PKey& k = key_for(a);
    const EncapsResult e = kem_encapsulate(k, a), e2 = kem_encapsulate(k, a);
    REQUIRE(e.shared_secret.size() == 32);
    REQUIRE(e.ciphertext != e2.ciphertext);                       // fresh randomness each time
    REQUIRE(kem_decapsulate(k, a, e.ciphertext) == e.shared_secret);
    REQUIRE(kem_decapsulate(k, a, e2.ciphertext) == e2.shared_secret);
    const Bytes m(32, 0x42);                                      // deterministic encapsulation (test hook)
    REQUIRE(kem_encapsulate(k, a, &m).ciphertext == kem_encapsulate(k, a, &m).ciphertext);
  }
}

TEST_CASE("ML-KEM negative tests: modified ciphertext (implicit rejection), wrong key, wrong sizes", "[kem][negative]") {
  for (Algo a : kKem) {
    INFO(algo_name(a));
    const PKey& k = key_for(a);
    const EncapsResult e = kem_encapsulate(k, a);
    for (size_t pos : {size_t{0}, e.ciphertext.size() / 2, e.ciphertext.size() - 1}) {
      Bytes bad = e.ciphertext;
      bad[pos] ^= 0x01;
      Bytes ss;
      REQUIRE(code_of([&] { ss = kem_decapsulate(k, a, bad); }) == ExitCode::Ok);  // NO error: FO transform with implicit rejection
      REQUIRE(ss.size() == 32);
      REQUIRE_FALSE(ct_equal(ss, e.shared_secret));                                 // ... but an unrelated secret
      REQUIRE(ss == kem_decapsulate(k, a, bad));                                    // deterministic pseudorandom K_bar
    }
    REQUIRE_FALSE(ct_equal(kem_decapsulate(key_for(a, 1), a, e.ciphertext), e.shared_secret));  // wrong private key
    REQUIRE(code_of([&] { kem_decapsulate(k, a, Bytes(e.ciphertext.begin(), e.ciphertext.end() - 1)); }) == ExitCode::BadSignature);
    REQUIRE(code_of([&] { kem_decapsulate(k, a, Bytes{}); }) == ExitCode::BadSignature);
    // modified public key: encapsulation still works but the holder of the real private key derives a different secret
    Bytes ek = raw_public_key(k);
    ek[5] ^= 0x01;
    bool differs = false;
    try {
      const EncapsResult e2 = kem_encapsulate(import_public_raw(a, ek), a);
      differs = !ct_equal(kem_decapsulate(k, a, e2.ciphertext), e2.shared_secret);
    } catch (const PqError&) { differs = true; }  // or rejected outright by the modulus check
    REQUIRE(differs);
  }
  REQUIRE(code_of([&] { kem_encapsulate(key_for(Algo::MlDsa44), Algo::MlDsa44); }) == ExitCode::AlgoMismatch);
  REQUIRE(code_of([&] { kem_decapsulate(key_for(Algo::MlKem512), Algo::MlKem768, Bytes(1088, 0)); }) == ExitCode::AlgoMismatch);
}

TEST_CASE("encodings are strict", "[encoding]") {
  REQUIRE(from_hex("00ff10") == Bytes({0x00, 0xff, 0x10}));
  REQUIRE(code_of([&] { from_hex("abc"); }) == ExitCode::Usage);
  REQUIRE(from_base64(to_base64(Bytes{1, 2, 3, 4, 5})) == Bytes({1, 2, 3, 4, 5}));
  REQUIRE(code_of([&] { from_base64("AB=="); }) == ExitCode::Usage);
  REQUIRE_FALSE(is_valid_utf8("\xff"));
  REQUIRE(is_valid_utf8("h\xc3\xa9llo"));
}

// ================================================================ KATs ============================
TEST_CASE("KAT runner passes on the shipped vectors", "[kat]") {
  ostringstream out;
  const KatSummary s = run_kat(PQ_KAT_PATH, out, false);
  INFO(out.str());
  REQUIRE(s.total > 40);
  REQUIRE(s.failed == 0);
}

TEST_CASE("KAT runner reports FAIL on a wrong expectation and Io on a missing file", "[kat]") {
  TempDir d;
  ofstream(d.file("bad.json")) << R"({"tests":[{"id":"x","type":"mldsa-keygen","algo":"mldsa-44","seed_hex":"00000000000000000000000000000000000000000000000000000000000000ff","pk_hex":"00"}]})";
  ostringstream out;
  REQUIRE(run_kat(d.file("bad.json"), out, false).failed == 1);
  REQUIRE(out.str().find("[FAIL]") != string::npos);
  REQUIRE(code_of([&] { run_kat(d.file("missing.json"), out, false); }) == ExitCode::Io);
}

// ================================================================ certificates ====================
namespace {
struct CertFixture {
  PKey ca = generate_key(Algo::MlDsa65), subj = generate_key(Algo::MlDsa44);
  Json cert;
  CertFixture() {
    CertIssueRequest r;
    r.subject = "alice@example.test";
    r.subject_algo = Algo::MlDsa44;
    r.subject_pub = &subj;
    r.ca_algo = Algo::MlDsa65;
    r.ca_priv = &ca;
    r.not_before = 1000;
    r.not_after = 100000;
    cert = issue_certificate(r);
  }
  ExitCode check(const Json& c, int64_t now = 5000, const string& iss = "") {
    return code_of([&] { verify_certificate(c, ca, Algo::MlDsa65, now, iss); });
  }
};
}  // namespace

TEST_CASE("certificate: issue, verify, and detect tampering", "[cert]") {
  CertFixture f;
  const CertCheck ok = verify_certificate(f.cert, f.ca, Algo::MlDsa65, 5000, "PQ-CA");
  REQUIRE(ok.subject == "alice@example.test");
  REQUIRE(public_key_fingerprint(ok.subject_key) == public_key_fingerprint(f.subj));
  REQUIRE(f.cert.contains("subject"));
  REQUIRE(f.cert.contains("public_key"));
  REQUIRE(f.cert.contains("issuer"));
  REQUIRE(f.cert.contains("signature"));

  for (const char* field : {"subject", "issuer", "serial", "public_key_algo", "signature_algo", "public_key", "signature"}) {
    Json t = f.cert;
    string v = t[field].get<string>();
    v[v.size() / 2] = (v[v.size() / 2] == 'A') ? 'B' : 'A';
    t[field] = v;
    INFO("tampered field: " << field);
    REQUIRE(f.check(t) != ExitCode::Ok);
  }
  { Json t = f.cert; t["subject"] = "mallory"; REQUIRE(f.check(t) == ExitCode::VerifyFailed); }          // signature covers the subject
  { Json t = f.cert; t["not_after"] = 9999999999LL; REQUIRE(f.check(t) == ExitCode::VerifyFailed); }     // ... and the validity period
  { Json t = f.cert; t["extra"] = "unsigned data"; REQUIRE(f.check(t) == ExitCode::CertInvalid); }       // unknown fields rejected
  { Json t = f.cert; t.erase("issuer"); REQUIRE(f.check(t) == ExitCode::CertInvalid); }                  // missing field
  { Json t = f.cert; t["not_before"] = "x"; REQUIRE(f.check(t) == ExitCode::CertInvalid); }             // wrong type
  REQUIRE(f.check(f.cert, 999) == ExitCode::CertInvalid);                                                // not yet valid
  REQUIRE(f.check(f.cert, 100001) == ExitCode::CertInvalid);                                             // expired
  REQUIRE(f.check(f.cert, 5000, "Other-CA") == ExitCode::CertInvalid);                                   // issuer mismatch
  const PKey other_ca = generate_key(Algo::MlDsa65);                                                     // signed by someone else
  REQUIRE(code_of([&] { verify_certificate(f.cert, other_ca, Algo::MlDsa65, 5000); }) == ExitCode::VerifyFailed);
  REQUIRE(code_of([&] { verify_certificate(f.cert, f.ca, Algo::MlDsa44, 5000); }) == ExitCode::CertInvalid);  // signature_algo != trusted CA algorithm
}

TEST_CASE("certificate: ML-KEM cannot be a CA, may be a subject, signatures are domain-separated", "[cert]") {
  CertFixture f;
  const PKey kem = generate_key(Algo::MlKem512);
  CertIssueRequest r;
  r.subject = "kem-server";
  r.subject_algo = Algo::MlKem512;
  r.subject_pub = &kem;
  r.ca_algo = Algo::MlDsa65;
  r.ca_priv = &f.ca;
  r.not_before = 0;
  r.not_after = 10;
  const Json kc = issue_certificate(r);
  REQUIRE(verify_certificate(kc, f.ca, Algo::MlDsa65, 5).public_key_algo == "mlkem-512");
  r.ca_algo = Algo::MlKem512;
  r.ca_priv = &kem;
  REQUIRE(code_of([&] { issue_certificate(r); }) == ExitCode::Unsupported);
  // a signature over the canonical TBS made WITHOUT the certificate context must not verify as a certificate
  Json forged = f.cert;
  const string tbs = canonical_tbs(forged);
  forged["signature"] = to_base64(dsa_sign(f.ca, Algo::MlDsa65, bytes_of(tbs)));
  REQUIRE(f.check(forged) == ExitCode::VerifyFailed);
}

// ================================================================ CLI =============================
TEST_CASE("CLI end-to-end: ML-DSA", "[cli]") {
  TempDir d;
  for (const char* algo : {"mldsa-44", "mldsa-65", "mldsa-87"}) {
    INFO(algo);
    const string pub = d.file(string(algo) + ".pub"), priv = d.file(string(algo) + ".key"), sig = d.file(string(algo) + ".sig");
    REQUIRE(cli({"keygen", "--algo", algo, "--pub", pub, "--priv", priv}).code == 0);
    REQUIRE(cli({"keygen", "--algo", algo, "--pub", pub, "--priv", priv}).code == 3);  // refuses to overwrite
    REQUIRE(cli({"sign", "--algo", algo, "--priv", priv, "--text", "h\xc3\xa9llo", "--out", sig}).code == 0);
    REQUIRE(cli({"verify", "--algo", algo, "--pub", pub, "--sig", sig, "--text", "h\xc3\xa9llo"}).code == 0);
    REQUIRE(cli({"verify", "--algo", algo, "--pub", pub, "--sig", sig, "--text", "hello"}).code == 1);
    REQUIRE(cli({"verify", "--algo", algo, "--pub", pub, "--sig", sig, "--text", "h\xc3\xa9llo", "--ctx", "x"}).code == 1);
    const R hex_res = cli({"sign", "--algo", algo, "--priv", priv, "--text", "x", "--deterministic"});
    REQUIRE(hex_res.code == 0);
    ofstream(d.file("h.sig")) << hex_res.out;
    REQUIRE(cli({"verify", "--algo", algo, "--pub", pub, "--sig", d.file("h.sig"), "--text", "x", "--encode", "hex"}).code == 0);
    REQUIRE(cli({"verify", "--algo", algo, "--pub", pub, "--sig", d.file("h.sig"), "--text", "x"}).code == 7);
    const R b64 = cli({"sign", "--algo", algo, "--priv", priv, "--text", "x", "--encode", "base64"});
    ofstream(d.file("b.sig")) << b64.out;
    REQUIRE(cli({"verify", "--algo", algo, "--pub", pub, "--sig", d.file("b.sig"), "--text", "x", "--encode", "base64"}).code == 0);
  }
  REQUIRE(cli({"verify", "--algo", "mldsa-65", "--pub", d.file("mldsa-44.pub"), "--sig", d.file("mldsa-44.sig"), "--text", "x"}).code == 5);
  REQUIRE(cli({"sign", "--algo", "mlkem-512", "--priv", d.file("mldsa-44.key"), "--text", "x", "--encode", "hex"}).code == 5);
  REQUIRE(cli({"verify", "--algo", "mldsa-44", "--pub", d.file("mldsa-65.pub"), "--sig", d.file("mldsa-44.sig"), "--text", "x"}).code == 5);
  REQUIRE(cli({"sign", "--algo", "mldsa-44", "--priv", d.file("mldsa-44.key"), "--text", "x", "--encode", "raw"}).code == 2);
  REQUIRE(cli({"sign", "--algo", "mldsa-44", "--priv", d.file("mldsa-44.key"), "--text", "\xff"}).code == 2);
  REQUIRE(cli({"sign", "--algo", "mldsa-44", "--priv", d.file("mldsa-44.key"), "--text", "x", "--ctx", string(256, 'a')}).code == 8);
  REQUIRE(cli({"sign", "--algo", "mldsa-99", "--priv", "x", "--text", "x"}).code == 6);
  REQUIRE(cli({"sign", "--bogus"}).code == 2);
  REQUIRE(cli({}).code == 2);
  REQUIRE(cli({"params"}).code == 0);
  REQUIRE(cli({"kat", "--kat", PQ_KAT_PATH}).code == 0);
  REQUIRE(cli({"--kat", PQ_KAT_PATH}).code == 0);
}

TEST_CASE("CLI end-to-end: ML-KEM (encaps, decaps, tampering, batch timing)", "[cli]") {
  TempDir d;
  const string pub = d.file("k.pub"), priv = d.file("k.key"), ct = d.file("ct.bin"), ss = d.file("ss.bin"), ss2 = d.file("ss2.bin");
  REQUIRE(cli({"keygen", "--algo", "mlkem-512", "--pub", pub, "--priv", priv}).code == 0);
  REQUIRE(cli({"encaps", "--algo", "mlkem-512", "--pub", pub, "--ct", ct, "--ss", ss}).code == 0);
  REQUIRE(fs::file_size(fs::u8path(ct)) == 768);
  REQUIRE(fs::file_size(fs::u8path(ss)) == 32);
  REQUIRE(cli({"decaps", "--algo", "mlkem-512", "--priv", priv, "--ct", ct, "--ss", ss2, "--expect", ss}).code == 0);
  Bytes c = read_file(ct);
  c[10] ^= 1;
  write_file(d.file("ct_bad.bin"), c);
  REQUIRE(cli({"decaps", "--algo", "mlkem-512", "--priv", priv, "--ct", d.file("ct_bad.bin"), "--ss", ss2}).code == 0);                // implicit rejection: no error ...
  REQUIRE(cli({"decaps", "--algo", "mlkem-512", "--priv", priv, "--ct", d.file("ct_bad.bin"), "--expect", ss}).code == 1);           // ... but secrets differ
  REQUIRE(cli({"keygen", "--algo", "mlkem-512", "--pub", d.file("w.pub"), "--priv", d.file("w.key")}).code == 0);
  REQUIRE(cli({"decaps", "--algo", "mlkem-512", "--priv", d.file("w.key"), "--ct", ct, "--expect", ss}).code == 1);                  // wrong private key
  write_file(d.file("short.bin"), Bytes(c.begin(), c.end() - 3));
  REQUIRE(cli({"decaps", "--algo", "mlkem-512", "--priv", priv, "--ct", d.file("short.bin")}).code == 7);                            // wrong length
  REQUIRE(cli({"decaps", "--algo", "mlkem-768", "--priv", priv, "--ct", ct}).code == 5);                                              // wrong parameter set
  REQUIRE(cli({"decaps", "--algo", "mldsa-44", "--priv", priv, "--ct", ct}).code == 5);                                               // signature algo on a KEM command
  REQUIRE(cli({"encaps", "--algo", "mlkem-512", "--pub", pub, "--ct", d.file("ct_hex.txt"), "--encode", "hex", "--ss", d.file("ss_hex.txt")}).code == 0);
  REQUIRE(cli({"decaps", "--algo", "mlkem-512", "--priv", priv, "--ct", d.file("ct_hex.txt"), "--encode", "hex", "--expect", d.file("ss_hex.txt")}).code == 0);

  const string dir = d.file("batch");
  REQUIRE(cli({"batch-encaps", "--algo", "mlkem-512", "--pub", pub, "--count", "25", "--outdir", dir}).code == 0);
  const R ok = cli({"batch-decaps", "--algo", "mlkem-512", "--priv", priv, "--dir", dir, "--threads", "4"});
  REQUIRE(ok.code == 0);
  REQUIRE(ok.out.find("25 ciphertexts, 25 matched expected secret, 0 MISMATCHED, 0 errors") != string::npos);
  Bytes t = read_file((fs::u8path(dir) / "ct_00003.bin").u8string());
  t[0] ^= 0x80;
  write_file((fs::u8path(dir) / "ct_00003.bin").u8string(), t);
  const R bad = cli({"batch-decaps", "--algo", "mlkem-512", "--priv", priv, "--dir", dir});
  REQUIRE(bad.code == 1);
  REQUIRE(bad.out.find("24 matched expected secret, 1 MISMATCHED") != string::npos);
}

TEST_CASE("CLI: batch verification of N ML-DSA signatures", "[cli][batch]") {
  TempDir d;
  const string pub = d.file("p.pub"), priv = d.file("p.key");
  REQUIRE(cli({"keygen", "--algo", "mldsa-44", "--pub", pub, "--priv", priv}).code == 0);
  string manifest = "# message<TAB>signature\n";
  for (int i = 0; i < 12; ++i) {
    const string m = "m" + to_string(i) + ".bin", s = m + ".sig";
    write_file(d.file(m), bytes_of("message " + to_string(i)));
    REQUIRE(cli({"sign", "--algo", "mldsa-44", "--priv", priv, "--in", d.file(m), "--out", d.file(s)}).code == 0);
    manifest += m + "\t" + s + "\n";
  }
  write_file(d.file("list.tsv"), bytes_of(manifest));
  const R ok = cli({"batch-verify", "--algo", "mldsa-44", "--pub", pub, "--manifest", d.file("list.tsv"), "--threads", "4"});
  REQUIRE(ok.code == 0);
  REQUIRE(ok.out.find("12 entries, 12 valid, 0 invalid, 0 errors") != string::npos);
  write_file(d.file("m3.bin"), bytes_of("tampered"));
  Bytes s5 = read_file(d.file("m5.bin.sig"));
  s5.pop_back();
  write_file(d.file("m5.bin.sig"), s5);
  const R bad = cli({"batch-verify", "--algo", "mldsa-44", "--pub", pub, "--dir", d.p.u8string(), "--threads", "2"});
  REQUIRE(bad.code == 1);
  REQUIRE(bad.out.find("12 entries, 10 valid, 1 invalid, 1 errors") != string::npos);
}

TEST_CASE("CLI: post-quantum certificate mini-project", "[cli][cert]") {
  TempDir d;
  REQUIRE(cli({"keygen", "--algo", "mldsa-44", "--pub", d.file("ca.pub"), "--priv", d.file("ca.key")}).code == 0);
  REQUIRE(cli({"keygen", "--algo", "mldsa-44", "--pub", d.file("s.pub"), "--priv", d.file("s.key")}).code == 0);
  REQUIRE(cli({"keygen", "--algo", "mlkem-512", "--pub", d.file("k.pub"), "--priv", d.file("k.key")}).code == 0);
  REQUIRE(cli({"cert-issue", "--ca-priv", d.file("ca.key"), "--subject", "Alice \xc3\xa9", "--subject-pub", d.file("s.pub"), "--out", d.file("c.json"), "--now", "1000", "--valid-days", "30"}).code == 0);
  REQUIRE(cli({"cert-verify", "--ca-pub", d.file("ca.pub"), "--cert", d.file("c.json"), "--now", "2000", "--expect-issuer", "PQ-CA"}).code == 0);
  REQUIRE(cli({"cert-show", "--cert", d.file("c.json")}).code == 0);
  REQUIRE(cli({"cert-verify", "--ca-pub", d.file("ca.pub"), "--cert", d.file("c.json"), "--now", "99999999"}).code == 10);        // expired
  REQUIRE(cli({"cert-verify", "--ca-pub", d.file("s.pub"), "--cert", d.file("c.json"), "--now", "2000"}).code == 1);              // not issued by this CA
  REQUIRE(cli({"cert-issue", "--ca-priv", d.file("k.key"), "--ca-algo", "mlkem-512", "--subject", "x", "--subject-pub", d.file("s.pub"), "--out", d.file("n.json")}).code == 5);  // KEM cannot be a CA
  REQUIRE(cli({"cert-issue", "--ca-priv", d.file("ca.key"), "--subject", "kem-host", "--subject-pub", d.file("k.pub"), "--subject-algo", "mlkem-512", "--out", d.file("kc.json"), "--now", "1000"}).code == 0);
  REQUIRE(cli({"cert-verify", "--ca-pub", d.file("ca.pub"), "--cert", d.file("kc.json"), "--now", "2000"}).code == 0);
  // tamper with the file on disk: change the subject
  const Bytes raw_cert = read_file(d.file("c.json"));
  string text(raw_cert.begin(), raw_cert.end());
  const size_t pos = text.find("Alice");
  REQUIRE(pos != string::npos);
  text.replace(pos, 5, "Mallo");
  write_file(d.file("t.json"), bytes_of(text));
  REQUIRE(cli({"cert-verify", "--ca-pub", d.file("ca.pub"), "--cert", d.file("t.json"), "--now", "2000"}).code == 1);
  write_file(d.file("junk.json"), bytes_of("{not json"));
  REQUIRE(cli({"cert-verify", "--ca-pub", d.file("ca.pub"), "--cert", d.file("junk.json")}).code == 10);
}

// ================================================================ bonus: formula-level ML-KEM =====
TEST_CASE("BONUS formula: NTT round trip and ring multiplication", "[formula]") {
  mt19937 g(1234);  // test data only
  int16_t f[256], h[256], a[256], b[256], prod[256], ref[256];
  for (int i = 0; i < 256; ++i) { f[i] = static_cast<int16_t>(g() % 3329); a[i] = f[i]; b[i] = static_cast<int16_t>(g() % 3329); }
  copy(f, f + 256, h);
  formula::ntt(h);
  formula::inv_ntt(h);
  for (int i = 0; i < 256; ++i) REQUIRE(h[i] == f[i]);
  // schoolbook negacyclic product in Z_q[x]/(x^256+1) must equal INTT(NTT(a) * NTT(b))
  fill(ref, ref + 256, 0);
  long long acc[256] = {0};
  for (int i = 0; i < 256; ++i)
    for (int j = 0; j < 256; ++j) {
      const int k = i + j;
      const long long v = static_cast<long long>(a[i]) * b[j];
      if (k < 256) acc[k] += v; else acc[k - 256] -= v;
    }
  for (int i = 0; i < 256; ++i) ref[i] = static_cast<int16_t>(((acc[i] % 3329) + 3329) % 3329);
  int16_t na[256], nb[256];
  copy(a, a + 256, na); copy(b, b + 256, nb);
  formula::ntt(na); formula::ntt(nb);
  formula::multiply_ntts(na, nb, prod);
  formula::inv_ntt(prod);
  for (int i = 0; i < 256; ++i) REQUIRE(prod[i] == ref[i]);
  // compress / decompress error bound: |x - decompress(compress(x))| <= q / 2^(d+1) (rounded up)
  for (int d : {1, 4, 5, 10, 11})
    for (int x = 0; x < 3329; ++x) {
      int e = abs(x - formula::decompress(formula::compress(static_cast<uint16_t>(x), d), d));
      e = min(e, 3329 - e);
      REQUIRE(e <= (3329 + (1 << (d + 1)) - 1) / (1 << (d + 1)));
    }
}

TEST_CASE("BONUS formula: ML-KEM from primitives equals OpenSSL bit for bit", "[formula]") {
  for (Algo a : kKem) {
    INFO(algo_name(a));
    Bytes d(32), z(32), m(32);
    for (size_t i = 0; i < 32; ++i) { d[i] = static_cast<uint8_t>(i + 1); z[i] = static_cast<uint8_t>(200 - i); m[i] = static_cast<uint8_t>(3 * i); }  // fixed TEST inputs
    Bytes seed;
    seed.reserve(d.size() + z.size());
    seed.insert(seed.end(), d.begin(), d.end());
    seed.insert(seed.end(), z.begin(), z.end());
    const formula::MlKemKeyPair kp = formula::mlkem_keygen_internal(a, d, z);
    const PKey ref = generate_key_from_seed(a, seed);
    REQUIRE(kp.ek == raw_public_key(ref));
    REQUIRE(kp.dk == raw_private_key(ref));
    REQUIRE(formula::mlkem_ek_check(a, kp.ek));
    const formula::MlKemEncaps e = formula::mlkem_encaps_internal(a, kp.ek, m);
    const EncapsResult er = kem_encapsulate(ref, a, &m);
    REQUIRE(e.ct == er.ciphertext);
    REQUIRE(e.ss == er.shared_secret);
    REQUIRE(formula::mlkem_decaps_internal(a, kp.dk, er.ciphertext) == er.shared_secret);   // library encaps -> formula decaps
    Bytes bad = e.ct;
    bad[3] ^= 0x10;
    REQUIRE(formula::mlkem_decaps_internal(a, kp.dk, bad) == kem_decapsulate(ref, a, bad)); // implicit rejection agrees too
    REQUIRE(formula::mlkem_decaps_internal(a, kp.dk, bad) != e.ss);
    Bytes bad_ek = kp.ek;                                                                    // coefficient >= q must fail the modulus check
    bad_ek[0] = 0xFF; bad_ek[1] |= 0x0F;
    REQUIRE_FALSE(formula::mlkem_ek_check(a, bad_ek));
  }
}
