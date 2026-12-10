// Lab 5 unit tests (Catch2 v3). Run with:  ctest --output-on-failure   (or ./sig_tests)
#include <openssl/evp.h>

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <random>
#include <sstream>

#include "sig/cli.hpp"
#include "sig/common.hpp"
#include "sig/encoding.hpp"
#include "sig/formula.hpp"
#include "sig/kat.hpp"
#include "sig/keys.hpp"
#include "sig/signer.hpp"

using namespace sig;
namespace fs = std::filesystem;

namespace {

// ---------------------------------------------------------------- helpers ------------------------
struct Combo { Algo algo; Hash hash; };
const Combo kCombos[] = {{Algo::EcdsaP256, Hash::Sha256}, {Algo::EcdsaP384, Hash::Sha256}, {Algo::EcdsaP384, Hash::Sha384},
                         {Algo::RsaPss3072, Hash::Sha256}, {Algo::RsaPss3072, Hash::Sha384}};

const PKey& key_for(Algo a, int slot = 0) {  // RSA-3072 keygen is slow: cache keys across tests
  static std::map<std::pair<int, int>, PKey> cache;
  const auto id = std::make_pair(static_cast<int>(a), slot);
  auto it = cache.find(id);
  if (it == cache.end()) it = cache.emplace(id, generate_key(a)).first;
  return it->second;
}

Bytes bytes_of(const std::string& s) { return Bytes(s.begin(), s.end()); }

template <class F>
ExitCode code_of(F&& f) {
  try { f(); } catch (const SigError& e) { return e.code(); }
  return ExitCode::Ok;
}

struct TempDir {
  fs::path p;
  TempDir() {
    std::random_device rd;  // test scratch-dir naming only
    p = fs::temp_directory_path() / ("sig_lab5_" + std::to_string(rd()) + "_" + std::to_string(rd()));
    fs::create_directories(p);
  }
  ~TempDir() { std::error_code ec; fs::remove_all(p, ec); }
  std::string file(const std::string& n) const { return (p / n).u8string(); }
};

struct R { int code; std::string out, err; };
R cli(const std::vector<std::string>& a) {
  std::ostringstream o, e;
  const int c = run_cli(a, o, e);
  return {c, o.str(), e.str()};
}

bool fails_to_verify(const std::function<bool()>& f) {  // "fails" = throws a SigError OR returns false
  try { return !f(); } catch (const SigError&) { return true; }
}

}  // namespace

// ================================================================ correctness ====================
TEST_CASE("sign/verify round trip for every algorithm and allowed hash", "[correct]") {
  const Bytes msg = bytes_of("The quick brown fox jumps over the lazy dog");
  for (const Combo& c : kCombos) {
    INFO(algo_name(c.algo) << "/" << hash_name(c.hash));
    const auto s = make_signer(key_for(c.algo), c.algo, c.hash);
    const auto v = make_verifier(key_for(c.algo), c.algo, c.hash);
    const Bytes sig = s->sign(msg);
    REQUIRE(sig.size() == raw_signature_size(c.algo));
    REQUIRE(v->verify(msg, sig));
  }
}

TEST_CASE("empty and large messages", "[correct]") {
  const Bytes big(1 << 20, 0xA5);
  for (Algo a : {Algo::EcdsaP256, Algo::RsaPss3072}) {
    const auto s = make_signer(key_for(a), a, Hash::Sha256);
    const auto v = make_verifier(key_for(a), a, Hash::Sha256);
    REQUIRE(v->verify(Bytes{}, s->sign(Bytes{})));
    REQUIRE(v->verify(big, s->sign(big)));
  }
}

TEST_CASE("ECDSA is deterministic (RFC 6979); RSA-PSS is randomised", "[correct]") {
  const Bytes msg = bytes_of("determinism");
  const auto e = make_signer(key_for(Algo::EcdsaP256), Algo::EcdsaP256, Hash::Sha256);
  REQUIRE(e->sign(msg) == e->sign(msg));
  const auto r = make_signer(key_for(Algo::RsaPss3072), Algo::RsaPss3072, Hash::Sha256);
  const auto rv = make_verifier(key_for(Algo::RsaPss3072), Algo::RsaPss3072, Hash::Sha256);
  const Bytes s1 = r->sign(msg), s2 = r->sign(msg);
  REQUIRE(s1 != s2);  // fresh 32-byte salt each time
  REQUIRE(rv->verify(msg, s1));
  REQUIRE(rv->verify(msg, s2));
}

TEST_CASE("KAT runner passes on the shipped vectors", "[kat]") {
  std::ostringstream out;
  const KatSummary s = run_kat(SIG_KAT_PATH, out, false);
  INFO(out.str());
  REQUIRE(s.total > 30);
  REQUIRE(s.failed == 0);
}

TEST_CASE("KAT runner reports FAIL for a wrong expected value", "[kat]") {
  TempDir d;
  std::ofstream(d.file("bad.json")) << R"({"tests":[{"id":"x","type":"ecdsa-sign","algo":"ecdsa-p256","hash":"sha256",
    "priv_hex":"c9afa9d845ba75166b5c215767b1d6934e50c3db36e89b127b8a622b120f6721","pub_hex":"04","msg_utf8":"sample","sig_hex":"00"}]})";
  std::ostringstream out;
  const KatSummary s = run_kat(d.file("bad.json"), out, false);
  REQUIRE(s.failed == 1);
  REQUIRE(out.str().find("[FAIL]") != std::string::npos);
  REQUIRE(code_of([&] { run_kat(d.file("missing.json"), out, false); }) == ExitCode::Io);
}

TEST_CASE("interoperability: Crypto++ ECDSA <-> OpenSSL", "[interop]") {
  const Bytes msg = bytes_of("interop");
  for (Combo c : {Combo{Algo::EcdsaP256, Hash::Sha256}, Combo{Algo::EcdsaP384, Hash::Sha384}}) {
    const PKey& k = key_for(c.algo);
    const EVP_MD* md = (c.hash == Hash::Sha256) ? EVP_sha256() : EVP_sha384();
    // Crypto++ (RFC 6979) signature -> DER -> OpenSSL verify
    const Bytes der = ecdsa_p1363_to_der(c.algo, make_signer(k, c.algo, c.hash)->sign(msg));
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    REQUIRE(EVP_DigestVerifyInit(ctx, nullptr, md, nullptr, k.get()) == 1);
    REQUIRE(EVP_DigestVerify(ctx, der.data(), der.size(), msg.data(), msg.size()) == 1);
    EVP_MD_CTX_free(ctx);
    // OpenSSL (random nonce) signature -> DER -> our decoder -> Crypto++ verify
    ctx = EVP_MD_CTX_new();
    REQUIRE(EVP_DigestSignInit(ctx, nullptr, md, nullptr, k.get()) == 1);
    std::size_t len = 0;
    REQUIRE(EVP_DigestSign(ctx, nullptr, &len, msg.data(), msg.size()) == 1);
    Bytes osig(len);
    REQUIRE(EVP_DigestSign(ctx, osig.data(), &len, msg.data(), msg.size()) == 1);
    osig.resize(len);
    EVP_MD_CTX_free(ctx);
    const Bytes raw = decode_signature(c.algo, osig, SigEncoding::Der, SigFormat::Der);
    REQUIRE(make_verifier(k, c.algo, c.hash)->verify(msg, raw));
  }
}

// ================================================================ negative tests =================
TEST_CASE("modified message / signature / public key / hash / algorithm all fail", "[negative]") {
  const Bytes msg = bytes_of("pay Alice 10 EUR");
  for (const Combo& c : kCombos) {
    INFO(algo_name(c.algo) << "/" << hash_name(c.hash));
    const PKey& k = key_for(c.algo);
    const Bytes sig = make_signer(k, c.algo, c.hash)->sign(msg);
    const auto v = make_verifier(k, c.algo, c.hash);
    REQUIRE(v->verify(msg, sig));

    Bytes m2 = msg; m2[0] ^= 1;                                   // modified message
    REQUIRE_FALSE(v->verify(m2, sig));
    for (std::size_t pos : {std::size_t{0}, sig.size() / 2, sig.size() - 1}) {  // modified signature
      Bytes s2 = sig; s2[pos] ^= 0x01;
      REQUIRE_FALSE(v->verify(msg, s2));
    }
    REQUIRE_FALSE(make_verifier(key_for(c.algo, 1), c.algo, c.hash)->verify(msg, sig));  // different public key

    const Bytes spki = encode_public_key(k, KeyFormat::Der);   // corrupted public key (byte flipped)
    Bytes bad = spki;
    bad[bad.size() - (is_ecdsa(c.algo) ? 10 : 100)] ^= 0x10;
    REQUIRE(fails_to_verify([&] { return make_verifier(load_public_key(bad, KeyFormat::Der, c.algo), c.algo, c.hash)->verify(msg, sig); }));

    const Hash other = (c.hash == Hash::Sha256) ? Hash::Sha384 : Hash::Sha256;  // wrong hash function
    if (code_of([&] { check_hash_policy(c.algo, other); }) == ExitCode::Ok)
      REQUIRE_FALSE(make_verifier(k, c.algo, other)->verify(msg, sig));
  }
}

TEST_CASE("wrong algorithm identifier is rejected with a precise error", "[negative]") {
  const Bytes p256 = encode_public_key(key_for(Algo::EcdsaP256), KeyFormat::Der);
  const Bytes p384 = encode_public_key(key_for(Algo::EcdsaP384), KeyFormat::Der);
  const Bytes rsa = encode_public_key(key_for(Algo::RsaPss3072), KeyFormat::Der);
  REQUIRE(code_of([&] { load_public_key(p256, KeyFormat::Der, Algo::EcdsaP384); }) == ExitCode::AlgoMismatch);
  REQUIRE(code_of([&] { load_public_key(p384, KeyFormat::Der, Algo::EcdsaP256); }) == ExitCode::AlgoMismatch);
  REQUIRE(code_of([&] { load_public_key(rsa, KeyFormat::Der, Algo::EcdsaP256); }) == ExitCode::AlgoMismatch);
  REQUIRE(code_of([&] { load_public_key(p256, KeyFormat::Der, Algo::RsaPss3072); }) == ExitCode::AlgoMismatch);
  REQUIRE(code_of([&] { parse_algo("ecdsa-p521"); }) == ExitCode::Unsupported);
  REQUIRE(code_of([&] { parse_algo("rsa-pkcs1v15-3072"); }) == ExitCode::Unsupported);
  REQUIRE(code_of([&] { parse_hash("md5"); }) == ExitCode::Unsupported);
}

TEST_CASE("hash policy: P-256 only with SHA-256", "[negative]") {
  REQUIRE(code_of([&] { check_hash_policy(Algo::EcdsaP256, Hash::Sha384); }) == ExitCode::HashPolicy);
  REQUIRE(code_of([&] { make_signer(key_for(Algo::EcdsaP256), Algo::EcdsaP256, Hash::Sha384); }) == ExitCode::HashPolicy);
  REQUIRE(code_of([&] { check_hash_policy(Algo::EcdsaP384, Hash::Sha384); }) == ExitCode::Ok);
}

TEST_CASE("malformed / corrupted key material fails closed", "[negative]") {
  const PKey& k = key_for(Algo::EcdsaP256);
  const Bytes pub_pem = encode_public_key(k, KeyFormat::Pem), priv_pem = encode_private_key(k, KeyFormat::Pem);
  const std::string ps(pub_pem.begin(), pub_pem.end());
  auto load_pub = [](const Bytes& b) { load_public_key(b, KeyFormat::Auto, Algo::EcdsaP256); };

  REQUIRE(code_of([&] { load_pub(Bytes{}); }) == ExitCode::BadKey);
  REQUIRE(code_of([&] { load_pub(bytes_of("not a key at all")); }) == ExitCode::BadKey);
  REQUIRE(code_of([&] { load_pub(Bytes(pub_pem.begin(), pub_pem.begin() + 60)); }) == ExitCode::BadKey);  // truncated PEM
  REQUIRE(code_of([&] { load_pub(Bytes(64, 0x30)); }) == ExitCode::BadKey);                               // garbage DER
  std::string flipped = ps;
  flipped[ps.find('\n') + 1 + 70] = (flipped[ps.find('\n') + 1 + 70] == 'A') ? 'B' : 'A';  // corrupt a base64 char in the body
  REQUIRE(code_of([&] { load_pub(bytes_of(flipped)); }) == ExitCode::BadKey);
  std::string wrong_label = ps;
  wrong_label.replace(wrong_label.find("PUBLIC KEY"), 10, "FOOBAR KEY");
  REQUIRE(code_of([&] { load_pub(bytes_of(wrong_label)); }) == ExitCode::BadKey);
  REQUIRE(code_of([&] { load_pub(priv_pem); }) == ExitCode::BadKey);                                      // private key where public expected
  REQUIRE(code_of([&] { load_private_key(pub_pem, KeyFormat::Auto, Algo::EcdsaP256); }) == ExitCode::BadKey);
  REQUIRE(code_of([&] { load_private_key(Bytes(priv_pem.begin(), priv_pem.begin() + 80), KeyFormat::Auto, Algo::EcdsaP256); }) == ExitCode::BadKey);

  EVP_PKEY* weak = EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", static_cast<std::size_t>(2048));  // below the 3072-bit minimum
  REQUIRE(weak != nullptr);
  const PKey weak_key(weak);
  REQUIRE(code_of([&] { load_public_key(encode_public_key(weak_key, KeyFormat::Der), KeyFormat::Der, Algo::RsaPss3072); }) == ExitCode::BadKey);
}

TEST_CASE("key files round-trip in PEM and DER", "[keys]") {
  for (Algo a : {Algo::EcdsaP256, Algo::EcdsaP384, Algo::RsaPss3072}) {
    const PKey& k = key_for(a);
    for (KeyFormat f : {KeyFormat::Pem, KeyFormat::Der}) {
      const PKey pub = load_public_key(encode_public_key(k, f), KeyFormat::Auto, a);
      const PKey priv = load_private_key(encode_private_key(k, f), KeyFormat::Auto, a);
      REQUIRE(public_key_fingerprint(pub) == public_key_fingerprint(k));
      const Bytes m = bytes_of("fmt");
      REQUIRE(make_verifier(pub, a, Hash::Sha256)->verify(m, make_signer(priv, a, Hash::Sha256)->sign(m)));
    }
  }
}

TEST_CASE("signature encodings: round trip, strict DER, unsupported combos", "[encoding]") {
  const Bytes msg = bytes_of("enc");
  for (Algo a : {Algo::EcdsaP256, Algo::EcdsaP384}) {
    const Bytes raw = make_signer(key_for(a), a, Hash::Sha256)->sign(msg);
    for (SigEncoding e : {SigEncoding::Raw, SigEncoding::Der, SigEncoding::Hex, SigEncoding::Base64})
      for (SigFormat f : {SigFormat::P1363, SigFormat::Der}) {
        if (e == SigEncoding::Raw && f == SigFormat::Der) continue;  // "raw" always means P1363
        REQUIRE(decode_signature(a, encode_signature(a, raw, e, f), e, f) == raw);
      }
  }
  // RSA: DER wrapper does not exist; raw/hex/base64 do
  const Bytes rsa = make_signer(key_for(Algo::RsaPss3072), Algo::RsaPss3072, Hash::Sha256)->sign(msg);
  REQUIRE(code_of([&] { encode_signature(Algo::RsaPss3072, rsa, SigEncoding::Der, SigFormat::Der); }) == ExitCode::Unsupported);
  REQUIRE(decode_signature(Algo::RsaPss3072, encode_signature(Algo::RsaPss3072, rsa, SigEncoding::Base64, SigFormat::P1363), SigEncoding::Base64, SigFormat::P1363) == rsa);
  REQUIRE(code_of([&] { parse_encoding("pem"); }) == ExitCode::Unsupported);

  // malformed signatures
  const Bytes raw256(64, 0x01);
  REQUIRE(code_of([&] { decode_signature(Algo::EcdsaP256, Bytes(63, 1), SigEncoding::Raw, SigFormat::P1363); }) == ExitCode::BadSignature);
  REQUIRE(code_of([&] { decode_signature(Algo::EcdsaP256, Bytes(65, 1), SigEncoding::Raw, SigFormat::P1363); }) == ExitCode::BadSignature);
  REQUIRE(code_of([&] { decode_signature(Algo::EcdsaP256, bytes_of("zz"), SigEncoding::Hex, SigFormat::P1363); }) == ExitCode::BadSignature);
  REQUIRE(code_of([&] { decode_signature(Algo::EcdsaP256, bytes_of("!!!!"), SigEncoding::Base64, SigFormat::P1363); }) == ExitCode::BadSignature);
  REQUIRE(code_of([&] { make_verifier(key_for(Algo::RsaPss3072), Algo::RsaPss3072, Hash::Sha256)->verify(msg, Bytes(383, 0)); }) == ExitCode::BadSignature);
  Bytes der = ecdsa_p1363_to_der(Algo::EcdsaP256, raw256);  // 30 44 02 20 .. 02 20 ..
  REQUIRE(der.size() == 70);
  Bytes nonminimal = {0x30, 0x45, 0x02, 0x21, 0x00};          // leading zero that is not required
  nonminimal.reserve(71);
  for (int i = 0; i < 32; ++i) nonminimal.push_back(0x01);
  nonminimal.push_back(0x02);
  nonminimal.push_back(0x20);
  for (int i = 0; i < 32; ++i) nonminimal.push_back(0x01);
  REQUIRE(code_of([&] { ecdsa_der_to_p1363(Algo::EcdsaP256, nonminimal); }) == ExitCode::BadSignature);
  Bytes trailing = der; trailing.push_back(0);
  REQUIRE(code_of([&] { ecdsa_der_to_p1363(Algo::EcdsaP256, trailing); }) == ExitCode::BadSignature);
  Bytes longform = der; longform[1] = 0x81;
  REQUIRE(code_of([&] { ecdsa_der_to_p1363(Algo::EcdsaP256, longform); }) == ExitCode::BadSignature);
}

TEST_CASE("hex / base64 / UTF-8 validators are strict", "[encoding]") {
  REQUIRE(from_hex("00ff10") == Bytes({0x00, 0xff, 0x10}));
  REQUIRE(code_of([&] { from_hex("abc"); }) == ExitCode::Usage);
  REQUIRE(code_of([&] { from_hex("0g"); }) == ExitCode::Usage);
  REQUIRE(from_base64(to_base64(Bytes{1, 2, 3, 4, 5})) == Bytes({1, 2, 3, 4, 5}));
  REQUIRE(code_of([&] { from_base64("AAA"); }) == ExitCode::Usage);
  REQUIRE(code_of([&] { from_base64("AB=="); }) == ExitCode::Usage);  // non-canonical trailing bits
  REQUIRE(is_valid_utf8("h\xc3\xa9llo \xe2\x82\xac"));
  REQUIRE_FALSE(is_valid_utf8("\xff"));
  REQUIRE_FALSE(is_valid_utf8("\xc0\xaf"));      // overlong
  REQUIRE_FALSE(is_valid_utf8("\xed\xa0\x80"));  // surrogate
}

// ================================================================ CLI + batch ====================
TEST_CASE("CLI end-to-end for every algorithm", "[cli]") {
  TempDir d;
  for (const char* algo : {"ecdsa-p256", "ecdsa-p384", "rsa-pss-3072"}) {
    INFO(algo);
    const std::string pub = d.file(std::string(algo) + ".pub.pem"), priv = d.file(std::string(algo) + ".priv.pem"), sigf = d.file(std::string(algo) + ".sig");
    REQUIRE(cli({"keygen", "--algo", algo, "--pub", pub, "--priv", priv}).code == 0);
    REQUIRE(cli({"keygen", "--algo", algo, "--pub", pub, "--priv", priv}).code == 3);  // refuses to overwrite
    REQUIRE(cli({"sign", "--algo", algo, "--priv", priv, "--text", "h\xc3\xa9llo", "--out", sigf}).code == 0);
    REQUIRE(cli({"verify", "--algo", algo, "--pub", pub, "--sig", sigf, "--text", "h\xc3\xa9llo"}).code == 0);
    REQUIRE(cli({"verify", "--algo", algo, "--pub", pub, "--sig", sigf, "--text", "hello"}).code == 1);   // modified message
    const R hex = cli({"sign", "--algo", algo, "--priv", priv, "--text", "x"});                           // on-screen default = hex
    REQUIRE(hex.code == 0);
    std::ofstream(d.file("hex.sig")) << hex.out;
    REQUIRE(cli({"verify", "--algo", algo, "--pub", pub, "--sig", d.file("hex.sig"), "--text", "x", "--encode", "hex"}).code == 0);
    REQUIRE(cli({"verify", "--algo", algo, "--pub", pub, "--sig", d.file("hex.sig"), "--text", "x"}).code == 7);  // raw expected, hex given
  }
  // wrong algorithm identifier / key mismatch / hash mismatch
  REQUIRE(cli({"verify", "--algo", "ecdsa-p384", "--pub", d.file("ecdsa-p256.pub.pem"), "--sig", d.file("ecdsa-p256.sig"), "--text", "x"}).code == 5);
  REQUIRE(cli({"verify", "--algo", "rsa-pss-3072", "--pub", d.file("ecdsa-p256.pub.pem"), "--sig", d.file("ecdsa-p256.sig"), "--text", "x"}).code == 5);
  REQUIRE(cli({"sign", "--algo", "ecdsa-p256", "--priv", d.file("ecdsa-p256.priv.pem"), "--text", "x", "--hash", "sha384"}).code == 8);
  REQUIRE(cli({"sign", "--algo", "ecdsa-p384", "--priv", d.file("ecdsa-p384.priv.pem"), "--text", "x", "--hash", "sha384", "--out", d.file("h384.sig")}).code == 0);
  REQUIRE(cli({"verify", "--algo", "ecdsa-p384", "--pub", d.file("ecdsa-p384.pub.pem"), "--sig", d.file("h384.sig"), "--text", "x", "--hash", "sha256"}).code == 1);
  // DER signatures & DER keys
  REQUIRE(cli({"keygen", "--algo", "ecdsa-p256", "--pub", d.file("k.pub.der"), "--priv", d.file("k.priv.der"), "--key-format", "der"}).code == 0);
  REQUIRE(cli({"sign", "--algo", "ecdsa-p256", "--priv", d.file("k.priv.der"), "--text", "x", "--out", d.file("k.sig"), "--encode", "der"}).code == 0);
  REQUIRE(cli({"verify", "--algo", "ecdsa-p256", "--pub", d.file("k.pub.der"), "--sig", d.file("k.sig"), "--text", "x", "--encode", "der"}).code == 0);
  REQUIRE(cli({"sign", "--algo", "rsa-pss-3072", "--priv", d.file("rsa-pss-3072.priv.pem"), "--text", "x", "--out", d.file("r.sig"), "--encode", "der"}).code == 6);
  // usage / malformed input
  REQUIRE(cli({}).code == 2);
  REQUIRE(cli({"sign", "--bogus"}).code == 2);
  REQUIRE(cli({"sign", "--algo", "ecdsa-p256", "--priv", "x"}).code == 2);               // no input
  REQUIRE(cli({"sign", "--algo", "ecdsa-p256", "--priv", d.file("ecdsa-p256.priv.pem"), "--text", "\xff\xfe"}).code == 2);  // invalid UTF-8
  REQUIRE(cli({"sign", "--algo", "ecdsa-p256", "--priv", d.file("ecdsa-p256.priv.pem"), "--text", "x", "--encode", "raw"}).code == 2);  // binary to terminal
  REQUIRE(cli({"sign", "--algo", "ecdsa-p999", "--priv", "x", "--text", "x"}).code == 6);
  REQUIRE(cli({"verify", "--algo", "ecdsa-p256", "--pub", d.file("nope.pem"), "--sig", "x", "--text", "x"}).code == 3);
  REQUIRE(cli({"kat", "--kat", SIG_KAT_PATH}).code == 0);
  REQUIRE(cli({"--kat", SIG_KAT_PATH}).code == 0);
  // --key alias accepted alongside --priv / --pub (uniform course CLI standard)
  REQUIRE(cli({"sign", "--algo", "ecdsa-p256", "--key", d.file("ecdsa-p256.priv.pem"), "--text", "alias", "--out", d.file("alias.sig")}).code == 0);
  REQUIRE(cli({"verify", "--algo", "ecdsa-p256", "--key", d.file("ecdsa-p256.pub.pem"), "--sig", d.file("alias.sig"), "--text", "alias"}).code == 0);
  REQUIRE(cli({"sign", "--algo", "ecdsa-p256", "--priv", d.file("ecdsa-p256.priv.pem"), "--key", d.file("ecdsa-p256.priv.pem"), "--text", "x"}).code == 2);
}

TEST_CASE("batch verification of N signatures", "[batch]") {
  TempDir d;
  const std::string pub = d.file("pub.pem"), priv = d.file("priv.pem");
  REQUIRE(cli({"keygen", "--algo", "ecdsa-p256", "--pub", pub, "--priv", priv}).code == 0);
  const int N = 12;
  std::string manifest = "# message<TAB>signature\n";
  for (int i = 0; i < N; ++i) {
    const std::string m = "msg" + std::to_string(i) + ".bin", s = m + ".sig";
    write_file(d.file(m), bytes_of("message number " + std::to_string(i)));
    REQUIRE(cli({"sign", "--algo", "ecdsa-p256", "--priv", priv, "--in", d.file(m), "--out", d.file(s)}).code == 0);
    manifest += m + "\t" + s + "\n";
  }
  write_file(d.file("list.tsv"), bytes_of(manifest));
  const R ok = cli({"batch-verify", "--algo", "ecdsa-p256", "--pub", pub, "--manifest", d.file("list.tsv"), "--threads", "4"});
  REQUIRE(ok.code == 0);
  REQUIRE(ok.out.find("12 entries, 12 valid, 0 invalid, 0 errors") != std::string::npos);

  write_file(d.file("msg3.bin"), bytes_of("tampered"));                  // one modified message
  Bytes s5 = read_file(d.file("msg5.bin.sig")); s5.pop_back();            // one truncated signature
  write_file(d.file("msg5.bin.sig"), s5);
  const R bad = cli({"batch-verify", "--algo", "ecdsa-p256", "--pub", pub, "--dir", d.p.u8string(), "--threads", "2"});
  REQUIRE(bad.code == 1);
  REQUIRE(bad.out.find("12 entries, 10 valid, 1 invalid, 1 errors") != std::string::npos);
  REQUIRE(cli({"batch-verify", "--algo", "ecdsa-p256", "--pub", pub, "--manifest", d.file("list.tsv"), "--dir", d.p.u8string()}).code == 2);
}

// ================================================================ bonus ==========================
TEST_CASE("BONUS formula-level ECDSA-P256 matches the library bit-for-bit", "[formula]") {
  formula::self_check_p256();
  const PKey& k = key_for(Algo::EcdsaP256);
  const Bytes msg = bytes_of("formula-level"), x = ec_private_scalar(k, Algo::EcdsaP256), q = ec_public_point_uncompressed(k);
  const Bytes lib = make_signer(k, Algo::EcdsaP256, Hash::Sha256)->sign(msg);
  const Bytes own = formula::ecdsa_p256_sha256_sign(x, msg);
  REQUIRE(own == lib);                                                      // RFC 6979 => identical signatures
  REQUIRE(formula::ecdsa_p256_sha256_verify(q, msg, lib));
  REQUIRE_FALSE(formula::ecdsa_p256_sha256_verify(q, bytes_of("other"), lib));
}

TEST_CASE("BONUS formula-level RSA-PSS (modexp + EMSA-PSS) interoperates with OpenSSL", "[formula]") {
  const PKey& k = key_for(Algo::RsaPss3072);
  const Bytes msg = bytes_of("pss from primitives");
  REQUIRE(make_verifier(k, Algo::RsaPss3072, Hash::Sha256)->verify(msg, formula::rsa_pss_sha256_sign(k, msg)));
  REQUIRE(formula::rsa_pss_sha256_verify(k, msg, make_signer(k, Algo::RsaPss3072, Hash::Sha256)->sign(msg)));
  const Bytes salt(32, 0x42);
  const Bytes em = formula::emsa_pss_encode_sha256(msg, 3071, salt);
  REQUIRE(em.size() == 384);
  REQUIRE(em.back() == 0xBC);
  REQUIRE((em.front() & 0x80) == 0);  // leftmost 8*emLen-emBits = 1 bit cleared
  REQUIRE(formula::emsa_pss_verify_sha256(msg, em, 3071, 32));
  REQUIRE_FALSE(formula::emsa_pss_verify_sha256(bytes_of("x"), em, 3071, 32));
  Bytes em2 = em; em2[100] ^= 1;
  REQUIRE_FALSE(formula::emsa_pss_verify_sha256(msg, em2, 3071, 32));
}
