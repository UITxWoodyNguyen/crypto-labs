#include "pq/kat.hpp"

#include <ostream>

#include "pq/dsa.hpp"
#include "pq/encoding.hpp"
#include "pq/json.hpp"
#include "pq/kem.hpp"
#include "pq/keys.hpp"

using namespace std;

namespace pq {

namespace {

Bytes hex_of(const Json& t, const char* k) { return from_hex(t.at(k).get<string>()); }
Bytes hex_opt(const Json& t, const char* k) { return t.contains(k) ? from_hex(t.at(k).get<string>()) : Bytes{}; }
Bytes message_of(const Json& t) {
  if (t.contains("msg_hex")) return from_hex(t.at("msg_hex").get<string>());
  const string s = t.at("msg_utf8").get<string>();
  return Bytes(s.begin(), s.end());
}
string cmp(const char* what, const Bytes& got, const Bytes& want) {
  return got == want ? "" : string(what) + " mismatch (got " + to_hex(got).substr(0, 48) + "..., want " + to_hex(want).substr(0, 48) + "...)";
}

string run_one(const Json& t) {
  const string type = t.at("type").get<string>();
  const Algo algo = parse_algo(t.at("algo").get<string>());
  if (type == "mlkem-keygen") {
    const PKey k = generate_key_from_seed(algo, hex_of(t, "seed_hex"));
    string r = cmp("ek", raw_public_key(k), hex_of(t, "ek_hex"));
    return r.empty() ? cmp("dk", raw_private_key(k), hex_of(t, "dk_hex")) : r;
  }
  if (type == "mlkem-encaps") {
    const PKey pub = import_public_raw(algo, hex_of(t, "ek_hex"));
    const Bytes m = hex_of(t, "m_hex");
    const EncapsResult e = kem_encapsulate(pub, algo, &m);
    string r = cmp("ciphertext", e.ciphertext, hex_of(t, "ct_hex"));
    return r.empty() ? cmp("shared secret", e.shared_secret, hex_of(t, "ss_hex")) : r;
  }
  if (type == "mlkem-decaps") {
    const PKey priv = generate_key_from_seed(algo, hex_of(t, "seed_hex"));
    const Bytes ss = kem_decapsulate(priv, algo, hex_of(t, "ct_hex"));
    string r = cmp("shared secret", ss, hex_of(t, "ss_hex"));
    if (r.empty() && t.value("expect_equal_to_original", true) == false && t.contains("original_ss_hex") && ss == hex_of(t, "original_ss_hex"))
      r = "implicit rejection failed: secret equals the original one";
    return r;
  }
  if (type == "mldsa-keygen") {
    return cmp("pk", raw_public_key(generate_key_from_seed(algo, hex_of(t, "seed_hex"))), hex_of(t, "pk_hex"));
  }
  if (type == "mldsa-sign") {
    const PKey k = generate_key_from_seed(algo, hex_of(t, "seed_hex"));
    SignOptions o;
    o.deterministic = true;
    o.context = hex_opt(t, "ctx_hex");
    const Bytes msg = message_of(t), sig = dsa_sign(k, algo, msg, o);
    string r = cmp("signature", sig, hex_of(t, "sig_hex"));
    if (r.empty() && !dsa_verify(k, algo, msg, sig, o.context)) r = "own signature failed to verify";
    return r;
  }
  if (type == "mldsa-verify") {
    const string expect = t.value("expect", "valid");
    string actual;
    try {
      const PKey pub = import_public_raw(algo, hex_of(t, "pk_hex"));
      actual = dsa_verify(pub, algo, message_of(t), hex_of(t, "sig_hex"), hex_opt(t, "ctx_hex")) ? "valid" : "invalid";
    } catch (const PqError& e) {
      actual = string("error:") + exit_code_name(e.code());
    }
    return actual == expect ? "" : "expected '" + expect + "' but got '" + actual + "'";
  }
  return "unknown vector type '" + type + "'";
}

}  // namespace

KatSummary run_kat(const string& path, ostream& out, bool verbose) {
  const Bytes raw = read_file(path, 256u * 1024u * 1024u);
  Json doc;
  try {
    doc = Json::parse(raw.begin(), raw.end());
  } catch (const Json::Exception& e) {
    throw PqError(ExitCode::Usage, string("KAT file is not valid JSON: ") + e.what());
  }
  if (!doc.contains("tests") || !doc["tests"].is_array()) throw PqError(ExitCode::Usage, "KAT file has no 'tests' array");
  KatSummary s;
  for (const Json& t : doc["tests"]) {
    ++s.total;
    const string id = t.value("id", "(no id)");
    string why;
    try {
      why = run_one(t);
    } catch (const PqError& e) {
      why = string("unexpected ") + exit_code_name(e.code()) + ": " + e.what();
    } catch (const Json::Exception& e) {
      why = string("malformed vector: ") + e.what();
    }
    if (why.empty()) {
      ++s.passed;
      out << "[PASS] " << id << "\n";
      if (verbose) out << "         source: " << t.value("source", "") << "\n";
    } else {
      ++s.failed;
      out << "[FAIL] " << id << " -- " << why << "\n";
    }
  }
  out << "\nKAT summary: " << s.passed << "/" << s.total << " passed, " << s.failed << " failed\n";
  return s;
}

}  // namespace pq
