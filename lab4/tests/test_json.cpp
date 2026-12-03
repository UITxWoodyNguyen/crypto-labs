// Unit tests for the in-house JSON implementation (src/json.hpp).
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <random>
#include <sstream>

#include "json.hpp"

using lab4::Json;

namespace {
bool rejects(const std::string& s) {
  try { Json::parse(s); } catch (const Json::Exception&) { return true; }
  return false;
}
}  // namespace

TEST_CASE("JsonParse.ScalarsAndStructure") {
  Json j = Json::parse(R"({"a":1,"b":-2,"c":3.5,"d":true,"e":false,"f":null,"g":"hi","h":[1,[2],{}],"i":{"x":{}}})");
  REQUIRE(j.is_object());
  CHECK((j["a"].get<int>()) == (1));
  CHECK((j["b"].get<int64_t>()) == (-2));
  CHECK((j["c"].get<double>()) == Catch::Approx(3.5));
  CHECK(j["d"].get<bool>());
  CHECK_FALSE(j["e"].get<bool>());
  CHECK(j["f"].is_null());
  CHECK((j["g"].get<std::string>()) == ("hi"));
  CHECK((j["h"].size()) == (3u));
  CHECK(j["h"].is_array());
  CHECK(j["i"]["x"].is_object());
  CHECK(j["i"]["x"].empty());
}

TEST_CASE("JsonParse.WhitespaceAndBom") {
  CHECK((Json::parse(" \t\r\n [ 1 , 2 ] \n").size()) == (2u));
  Json a = Json::parse("\xEF\xBB\xBF{\"k\": 1}");
  CHECK((a["k"].get<int>()) == (1));
}

TEST_CASE("JsonParse.StringEscapesAndUnicode") {
  Json j = Json::parse(R"(["a\"b\\c\/d\b\f\n\r\t", "\u0041\u00e9\u20ac", "\ud83d\ude00", "\u0000"])");
  CHECK((j.begin()->get<std::string>()) == (std::string("a\"b\\c/d\b\f\n\r\t")));
  auto it = j.begin(); ++it;
  CHECK((it->get<std::string>()) == ("A\xC3\xA9\xE2\x82\xAC"));  // A é €
  ++it;
  CHECK((it->get<std::string>()) == ("\xF0\x9F\x98\x80"));       // U+1F600 via surrogate pair
  ++it;
  CHECK((it->get<std::string>()) == (std::string(1, '\0')));
  CHECK((Json::parse("\"\xC3\xA9 \xF0\x9F\x98\x80\"").get<std::string>()) == ("\xC3\xA9 \xF0\x9F\x98\x80"));  // raw UTF-8
}

TEST_CASE("JsonParse.Numbers") {
  CHECK((Json::parse("0").get<int>()) == (0));
  CHECK((Json::parse("-0").get<int>()) == (0));
  CHECK((Json::parse("9223372036854775807").get<int64_t>()) == (INT64_MAX));
  CHECK((Json::parse("-9223372036854775808").get<int64_t>()) == (INT64_MIN));
  CHECK(Json::parse("9223372036854775808").type() == Json::Type::Float);  // overflow -> double
  CHECK((Json::parse("1e3").get<double>()) == Catch::Approx(1000.0));
  CHECK((Json::parse("-1.25E-2").get<double>()) == Catch::Approx(-0.0125));
  CHECK((Json::parse("1000000").get<uint64_t>()) == (1000000u));
  CHECK_THROWS_AS((Json::parse("-1").get<uint64_t>()), Json::Exception);  // negative -> unsigned refused
  CHECK_THROWS_AS((Json::parse("300").get<uint8_t>()), Json::Exception);  // narrowing refused
  CHECK_THROWS_AS((Json::parse("1.5").get<int>()), Json::Exception);      // float -> int refused
}

TEST_CASE("JsonParse.MalformedIsRejected") {
  for (const char* bad : {
           "", " ", "{", "}", "[", "]", "[1,]", "[,1]", "{\"a\":1,}", "{,}", "{\"a\"}", "{\"a\":}", "{a:1}",
           "{'a':1}", "[1 2]", "[1,,2]", "tru", "nul", "True", "NaN", "Infinity", "-", "+1", ".5", "1.", "1e", "1e+",
           "01", "-01", "00", "0x10", "1 2", "{} {}", "[] x", "\"abc", "\"a\\", "\"\\x41\"", "\"\\u12\"", "\"\\u12G4\"",
           "\"\\ud800\"", "\"\\ud800\\u0041\"", "\"\\udc00\"", "// c\n1", "/* c */ 1", "[1]//x", "\"a\nb\"", "\"a\tb\""}) {
    INFO("accepted: " << bad);
    CHECK(rejects(bad));
  }
}

TEST_CASE("JsonParse.InvalidUtf8Rejected") {
  for (const char* bad : {"\"\xC3\"", "\"\xC0\x80\"", "\"\xE0\x80\x80\"", "\"\xED\xA0\x80\"", "\"\xF4\x90\x80\x80\"",
                          "\"\xFF\"", "\"\x80\"", "\"\xC3\x28\""})
    CHECK(rejects(bad));
}

TEST_CASE("JsonParse.DuplicateKeysRejected") {
  CHECK(rejects(R"({"a":1,"a":2})"));
  CHECK(rejects(R"({"x":{"a":1,"b":2,"a":3}})"));
  CHECK_FALSE(rejects(R"({"a":{"x":1},"b":{"x":2}})"));  // same key in different objects is fine
}

TEST_CASE("JsonParse.DepthBombRejectedWithoutCrash") {
  CHECK_FALSE(rejects(std::string(Json::kMaxDepth, '[') + std::string(Json::kMaxDepth, ']')));
  CHECK(rejects(std::string(Json::kMaxDepth + 1, '[') + std::string(Json::kMaxDepth + 1, ']')));
  CHECK(rejects(std::string(1000000, '[')));  // would overflow the stack in a naive parser
  CHECK(rejects(std::string(300000, '{') ));
}

TEST_CASE("JsonParse.FromStreamAndErrors") {
  std::istringstream ok(R"({"tests":[1,2,3]})");
  CHECK((Json::parse(ok)["tests"].size()) == (3u));
  std::istringstream bad("{ not json");
  CHECK_THROWS_AS((Json::parse(bad)), Json::Exception);
}

TEST_CASE("JsonAccess.TypeSafetyAndDefaults") {
  Json j = Json::parse(R"({"n":5,"s":"x"})");
  CHECK_THROWS_AS((j["n"].get<std::string>()), Json::Exception);
  CHECK_THROWS_AS((j["s"].get<int>()), Json::Exception);
  CHECK_THROWS_AS((j["s"].get<bool>()), Json::Exception);
  const Json& c = j;
  CHECK_THROWS_AS((c["missing"]), Json::Exception);
  CHECK_THROWS_AS((c.at("missing")), Json::Exception);
  CHECK((c.value("n", 9)) == (5));
  CHECK((c.value("absent", 9)) == (9));
  CHECK((c.value("absent", "dflt")) == ("dflt"));
  CHECK_THROWS_AS((c.value("s", 0)), Json::Exception);  // present but wrong type: not silently defaulted
  CHECK((Json(5).value("k", 7)) == (7));             // non-object => default
  CHECK_FALSE(Json(5).contains("k"));
  CHECK(c.contains("n"));
  CHECK_THROWS_AS((Json(5)["k"]), Json::Exception);
  CHECK_THROWS_AS((Json(5).begin()), Json::Exception);
}

TEST_CASE("JsonBuild.OperatorsAndInitializerLists") {
  Json j;                         // null -> object on first key
  j["a"] = 1;
  j["b"] = "text";
  j["c"] = nullptr;
  j["d"] = std::vector<std::string>{"x", "y"};
  j["e"] = Json::object();
  j["f"] = Json::array();
  j["f"].push_back(1);
  j["f"].push_back({{"k", true}});
  Json v = {{"not_before", "2026"}, {"valid", true}, {"n", 3.5}};
  j["g"] = v;
  CHECK((j.dump()) == (R"({"a":1,"b":"text","c":null,"d":["x","y"],"e":{},"f":[1,{"k":true}],"g":{"not_before":"2026","valid":true,"n":3.5}})"));
  CHECK((j["a"]) == (1));
  CHECK((j["b"]) == ("text"));
  CHECK((j["g"]["valid"]) == (true));
  CHECK((j["a"]) != (2));
  Json single = {{"is_ca", false}};
  CHECK((single.dump()) == (R"({"is_ca":false})"));
  size_t sz = 77;
  long lg = -4;
  j["h"] = sz;
  j["i"] = lg;
  CHECK((j["h"].get<size_t>()) == (77u));
  CHECK((j["i"].get<long>()) == (-4));
  CHECK_THROWS_AS((Json(UINT64_MAX)), Json::Exception);  // does not fit a JSON int64
}

TEST_CASE("JsonDump.PrettyFormat") {
  Json j = Json::parse(R"({"a":[1,2],"b":{"c":"d"},"e":[],"f":{}})");
  CHECK((j.dump(2)) == ("{\n  \"a\": [\n    1,\n    2\n  ],\n  \"b\": {\n    \"c\": \"d\"\n  },\n  \"e\": [],\n  \"f\": {}\n}"));
}

TEST_CASE("JsonDump.EscapingAndInvalidUtf8Replacement") {
  Json j = std::string("q\"\\\b\f\n\r\t\x01\x1f");
  CHECK((j.dump()) == ("\"q\\\"\\\\\\b\\f\\n\\r\\t\\u0001\\u001f\""));
  // Attacker-controlled bytes (e.g. from a certificate) can never produce invalid UTF-8 output.
  Json bad = std::string("ok\xFF\xC3\x28\xED\xA0\x80\xF0\x9F\x98");
  std::string out = bad.dump();
  CHECK_NOTHROW((Json::parse(out)));  // output is itself valid JSON / UTF-8
  CHECK((out.find("\xEF\xBF\xBD")) != (std::string::npos));
  CHECK((Json("\xC3\xA9\xE2\x82\xAC").dump()) == ("\"\xC3\xA9\xE2\x82\xAC\""));  // valid UTF-8 is preserved
}

TEST_CASE("JsonDump.FloatsAndSpecialValues") {
  CHECK((Json(1.0).dump()) == ("1.0"));
  CHECK((Json(0.1).dump()) == ("0.10000000000000001"));  // %.17g: exact round-trip
  CHECK((Json::parse(Json(0.1).dump()).get<double>()) == Catch::Approx(0.1));
  CHECK((Json(std::nan("")).dump()) == ("null"));        // JSON has no NaN
  CHECK((Json(INFINITY).dump()) == ("null"));
}

TEST_CASE("JsonRoundTrip.ParseDumpParseIsStable") {
  const char* docs[] = {
      R"({"tests":[{"id":"x","algo":"sha256","msg_hex":"616263","outlen":32,"expected_hex":"ba78"}]})",
      R"([null,true,false,0,-1,1.5,"","\u00e9\ud83d\ude00",[],{},[[[]]],{"a":{"b":{"c":[1,2,{"d":null}]}}}])",
  };
  for (auto d : docs) {
    Json a = Json::parse(d);
    CHECK((Json::parse(a.dump())) == (a));
    CHECK((Json::parse(a.dump(4))) == (a));
    CHECK((Json::parse(a.dump(4)).dump()) == (a.dump()));
  }
}

TEST_CASE("JsonEquality.ObjectsAreOrderInsensitive") {
  CHECK((Json::parse(R"({"a":1,"b":2})")) == (Json::parse(R"({"b":2,"a":1})")));
  CHECK((Json::parse(R"({"a":1})")) != (Json::parse(R"({"a":2})")));
  CHECK((Json::parse(R"({"a":1})")) != (Json::parse(R"({"a":1,"b":2})")));
  CHECK((Json(1)) == (Json(1.0)));
  CHECK((Json("1")) != (Json(1)));
}

// Mutation fuzzing: random byte edits of a valid document must either parse or throw
// Json::Exception - never crash, hang, or throw anything else. A parsed result must re-dump to valid JSON.
TEST_CASE("JsonFuzz.MutatedInputsNeverCrash") {
  const std::string seed = R"({"tests":[{"id":"SHA256-abc","algo":"sha256","msg_text":"abc","outlen":32,"x":[1,-2,3.5e2,true,null,"\u00e9\ud83d\ude00"],"expected_hex":"ba7816bf"}],"n":{"a":{"b":[]}}})";
  std::mt19937 g(2026);
  size_t parsed = 0, rejected = 0;
  for (int iter = 0; iter < 20000; ++iter) {
    std::string m = seed;
    int edits = 1 + static_cast<int>(g() % 4);
    for (int e = 0; e < edits; ++e) {
      size_t pos = g() % m.size();
      switch (g() % 4) {
        case 0: m[pos] = static_cast<char>(g() & 0xFF); break;
        case 1: m.erase(pos, 1 + g() % 3); if (m.empty()) m = "x"; break;
        case 2: m.insert(pos, 1, "{}[]\",:\\ \x80" "\xFF" "0-"[g() % 14]); break;
        default: m.resize(pos + 1); break;
      }
    }
    try {
      Json j = Json::parse(m);
      ++parsed;
      CHECK_NOTHROW((Json::parse(j.dump())));
    } catch (const Json::Exception&) {
      ++rejected;
    }
  }
  CAPTURE(parsed);
  CAPTURE(rejected);
  CHECK((rejected) > (1000u));
}
