#include "kat_runner.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include "hash_engine.hpp"
#include "json.hpp"
#include "util.hpp"

namespace lab4 {

using json = Json;

static std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  return s;
}

KatSummary run_kat_file(const std::string& path, std::ostream& out, bool verbose) {
  std::ifstream f(u8path_of(path));
  if (!f) throw Error(EXIT_IO, "cannot open KAT file: " + path);
  json doc;
  try {
    doc = json::parse(f);
  } catch (const Json::Exception& e) {
    throw Error(EXIT_IO, std::string("malformed KAT JSON: ") + e.what());
  }
  if (!doc.is_object() || !doc.contains("tests") || !doc["tests"].is_array())
    throw Error(EXIT_IO, "KAT file must contain a \"tests\" array");

  KatSummary sum;
  for (const auto& t : doc["tests"]) {
    ++sum.total;
    std::string id = "test#" + std::to_string(sum.total);
    std::string algo = "?";
    bool pass = false;
    std::string why;
    try {
      id = t.value("id", id);        // wrong-typed fields throw -> recorded as FAIL below
      algo = t.value("algo", algo);
      const AlgoInfo& a = lookup_algo(algo, /*allow_legacy=*/false);
      size_t outlen = t.value("outlen", static_cast<size_t>(0));
      Hasher h(a, outlen);
      if (t.contains("msg_hex")) {
        Bytes m = from_hex(t.at("msg_hex").get<std::string>());
        h.update(m.data(), m.size());
      } else if (t.contains("msg_text")) {
        std::string m = t.at("msg_text").get<std::string>();
        h.update(reinterpret_cast<const uint8_t*>(m.data()), m.size());
      } else if (t.contains("msg_pattern")) {
        std::string pat = t.at("msg_pattern").get<std::string>();
        uint64_t rep = t.at("repeat").get<uint64_t>();
        if (pat.empty()) throw Error(EXIT_USAGE, "empty msg_pattern");
        for (uint64_t i = 0; i < rep; ++i) h.update(reinterpret_cast<const uint8_t*>(pat.data()), pat.size());
      } else {
        throw Error(EXIT_USAGE, "no message field (msg_hex|msg_text|msg_pattern)");
      }
      std::string got = to_hex(h.finalize());
      std::string exp = lower(t.at("expected_hex").get<std::string>());
      pass = (got == exp);
      if (!pass) why = "expected " + exp + "\n         got      " + got;
    } catch (const std::exception& e) {  // any malformed entry => FAIL (never skipped)
      why = e.what();
    }
    if (pass) ++sum.passed; else ++sum.failed;
    out << (pass ? "[PASS] " : "[FAIL] ") << id << " (" << algo << ")\n";
    if (!pass && !why.empty()) out << "       " << why << "\n";
    else if (verbose && t.contains("source")) out << "       source: " << t["source"].get<std::string>() << "\n";
  }
  out << "----------------------------------------\n"
      << "KAT summary: total=" << sum.total << " passed=" << sum.passed << " failed=" << sum.failed
      << (sum.all_passed() ? "  => ALL PASS\n" : "  => FAILURE\n");
  return sum;
}

}  // namespace lab4
