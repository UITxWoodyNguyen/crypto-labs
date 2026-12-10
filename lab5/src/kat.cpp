#include "sig/kat.hpp"

#include <nlohmann/json.hpp>
#include <ostream>

#include "sig/encoding.hpp"
#include "sig/keys.hpp"
#include "sig/signer.hpp"

namespace sig {

using nlohmann::json;

namespace {

Bytes message_of(const json& t) {
  if (t.contains("msg_hex")) return from_hex(t.at("msg_hex").get<std::string>());
  if (t.contains("msg_utf8")) {
    const std::string s = t.at("msg_utf8").get<std::string>();
    return Bytes(s.begin(), s.end());
  }
  throw SigError(ExitCode::Usage, "vector has neither msg_hex nor msg_utf8");
}

// Returns "" on pass, otherwise a human-readable failure reason.
std::string run_ecdsa_sign(const json& t) {
  const Algo algo = parse_algo(t.at("algo").get<std::string>());
  const Hash hash = parse_hash(t.at("hash").get<std::string>());
  const Bytes msg = message_of(t);
  const Bytes expected = from_hex(t.at("sig_hex").get<std::string>());
  const Bytes got = ecdsa_sign_raw(algo, hash, from_hex(t.at("priv_hex").get<std::string>()), msg);
  if (got != expected) return "signature mismatch: got " + to_hex(got);
  if (!ecdsa_verify_raw(algo, hash, from_hex(t.at("pub_hex").get<std::string>()), msg, got)) return "own signature failed to verify";
  return "";
}

std::string run_verify(const json& t) {
  const std::string expect = t.value("expect", "valid");
  std::string actual;
  try {
    const Algo algo = parse_algo(t.at("algo").get<std::string>());
    const Hash hash = parse_hash(t.at("hash").get<std::string>());
    const PKey pub = load_public_key(from_hex(t.at("pub_spki_hex").get<std::string>()), KeyFormat::Der, algo);
    const SigFormat fmt = parse_sig_format(t.value("sig_format", "raw"));
    const std::string sig_hex = t.at("sig_hex").get<std::string>();
    const Bytes sig = decode_signature(algo, Bytes(sig_hex.begin(), sig_hex.end()), SigEncoding::Hex, fmt);
    actual = make_verifier(pub, algo, hash)->verify(message_of(t), sig) ? "valid" : "invalid";
  } catch (const SigError& e) {
    actual = std::string("error:") + exit_code_name(e.code());
  }
  return actual == expect ? "" : "expected '" + expect + "' but got '" + actual + "'";
}

}  // namespace

KatSummary run_kat(const std::string& path, std::ostream& out, bool verbose) {
  const Bytes raw = read_file(path, 64u * 1024u * 1024u);
  json doc;
  try {
    doc = json::parse(raw.begin(), raw.end());
  } catch (const json::exception& e) {
    throw SigError(ExitCode::Usage, std::string("KAT file is not valid JSON: ") + e.what());
  }
  if (!doc.contains("tests") || !doc["tests"].is_array()) throw SigError(ExitCode::Usage, "KAT file has no 'tests' array");

  KatSummary sum;
  for (const json& t : doc["tests"]) {
    ++sum.total;
    const std::string id = t.value("id", "(no id)");
    std::string why;
    try {
      const std::string type = t.at("type").get<std::string>();
      if (type == "ecdsa-sign") why = run_ecdsa_sign(t);
      else if (type == "verify") why = run_verify(t);
      else why = "unknown vector type '" + type + "'";
    } catch (const SigError& e) {
      why = std::string("unexpected ") + exit_code_name(e.code()) + ": " + e.what();
    } catch (const json::exception& e) {
      why = std::string("malformed vector: ") + e.what();
    }
    if (why.empty()) {
      ++sum.passed;
      out << "[PASS] " << id << "\n";
      if (verbose) out << "         source: " << t.value("source", "") << "\n";
    } else {
      ++sum.failed;
      out << "[FAIL] " << id << " -- " << why << "\n";
    }
  }
  out << "\nKAT summary: " << sum.passed << "/" << sum.total << " passed, " << sum.failed << " failed\n";
  return sum;
}

}  // namespace sig
