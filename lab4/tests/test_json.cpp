// Unit tests for the in-house JSON implementation (src/json.hpp).
#include <gtest/gtest.h>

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

TEST(JsonParse, ScalarsAndStructure) {
  Json j = Json::parse(R"({"a":1,"b":-2,"c":3.5,"d":true,"e":false,"f":null,"g":"hi","h":[1,[2],{}],"i":{"x":{}}})");
  ASSERT_TRUE(j.is_object());
  EXPECT_EQ(j["a"].get<int>(), 1);
  EXPECT_EQ(j["b"].get<int64_t>(), -2);
  EXPECT_DOUBLE_EQ(j["c"].get<double>(), 3.5);
  EXPECT_TRUE(j["d"].get<bool>());
  EXPECT_FALSE(j["e"].get<bool>());
  EXPECT_TRUE(j["f"].is_null());
  EXPECT_EQ(j["g"].get<std::string>(), "hi");
  EXPECT_EQ(j["h"].size(), 3u);
  EXPECT_TRUE(j["h"].is_array());
  EXPECT_TRUE(j["i"]["x"].is_object());
  EXPECT_TRUE(j["i"]["x"].empty());
}

TEST(JsonParse, WhitespaceAndBom) {
  EXPECT_EQ(Json::parse(" \t\r\n [ 1 , 2 ] \n").size(), 2u);
  Json a = Json::parse("\xEF\xBB\xBF{\"k\": 1}");
  EXPECT_EQ(a["k"].get<int>(), 1);
}

TEST(JsonParse, StringEscapesAndUnicode) {
  Json j = Json::parse(R"(["a\"b\\c\/d\b\f\n\r\t", "\u0041\u00e9\u20ac", "\ud83d\ude00", "\u0000"])");
  EXPECT_EQ(j.begin()->get<std::string>(), std::string("a\"b\\c/d\b\f\n\r\t"));
  auto it = j.begin(); ++it;
  EXPECT_EQ(it->get<std::string>(), "A\xC3\xA9\xE2\x82\xAC");  // A é €
  ++it;
  EXPECT_EQ(it->get<std::string>(), "\xF0\x9F\x98\x80");       // U+1F600 via surrogate pair
  ++it;
  EXPECT_EQ(it->get<std::string>(), std::string(1, '\0'));
  EXPECT_EQ(Json::parse("\"\xC3\xA9 \xF0\x9F\x98\x80\"").get<std::string>(), "\xC3\xA9 \xF0\x9F\x98\x80");  // raw UTF-8
}

TEST(JsonParse, Numbers) {
  EXPECT_EQ(Json::parse("0").get<int>(), 0);
  EXPECT_EQ(Json::parse("-0").get<int>(), 0);
  EXPECT_EQ(Json::parse("9223372036854775807").get<int64_t>(), INT64_MAX);
  EXPECT_EQ(Json::parse("-9223372036854775808").get<int64_t>(), INT64_MIN);
  EXPECT_TRUE(Json::parse("9223372036854775808").type() == Json::Type::Float);  // overflow -> double
  EXPECT_DOUBLE_EQ(Json::parse("1e3").get<double>(), 1000.0);
  EXPECT_DOUBLE_EQ(Json::parse("-1.25E-2").get<double>(), -0.0125);
  EXPECT_EQ(Json::parse("1000000").get<uint64_t>(), 1000000u);
  EXPECT_THROW(Json::parse("-1").get<uint64_t>(), Json::Exception);  // negative -> unsigned refused
  EXPECT_THROW(Json::parse("300").get<uint8_t>(), Json::Exception);  // narrowing refused
  EXPECT_THROW(Json::parse("1.5").get<int>(), Json::Exception);      // float -> int refused
}

TEST(JsonParse, MalformedIsRejected) {
  for (const char* bad : {
           "", " ", "{", "}", "[", "]", "[1,]", "[,1]", "{\"a\":1,}", "{,}", "{\"a\"}", "{\"a\":}", "{a:1}",
           "{'a':1}", "[1 2]", "[1,,2]", "tru", "nul", "True", "NaN", "Infinity", "-", "+1", ".5", "1.", "1e", "1e+",
           "01", "-01", "00", "0x10", "1 2", "{} {}", "[] x", "\"abc", "\"a\\", "\"\\x41\"", "\"\\u12\"", "\"\\u12G4\"",
           "\"\\ud800\"", "\"\\ud800\\u0041\"", "\"\\udc00\"", "// c\n1", "/* c */ 1", "[1]//x", "\"a\nb\"", "\"a\tb\""})
    EXPECT_TRUE(rejects(bad)) << "accepted: " << bad;
}

TEST(JsonParse, InvalidUtf8Rejected) {
  for (const char* bad : {"\"\xC3\"", "\"\xC0\x80\"", "\"\xE0\x80\x80\"", "\"\xED\xA0\x80\"", "\"\xF4\x90\x80\x80\"",
                          "\"\xFF\"", "\"\x80\"", "\"\xC3\x28\""})
    EXPECT_TRUE(rejects(bad));
}

TEST(JsonParse, DuplicateKeysRejected) {
  EXPECT_TRUE(rejects(R"({"a":1,"a":2})"));
  EXPECT_TRUE(rejects(R"({"x":{"a":1,"b":2,"a":3}})"));
  EXPECT_FALSE(rejects(R"({"a":{"x":1},"b":{"x":2}})"));  // same key in different objects is fine
}

TEST(JsonParse, DepthBombRejectedWithoutCrash) {
  EXPECT_FALSE(rejects(std::string(Json::kMaxDepth, '[') + std::string(Json::kMaxDepth, ']')));
  EXPECT_TRUE(rejects(std::string(Json::kMaxDepth + 1, '[') + std::string(Json::kMaxDepth + 1, ']')));
  EXPECT_TRUE(rejects(std::string(1000000, '[')));  // would overflow the stack in a naive parser
  EXPECT_TRUE(rejects(std::string(300000, '{') ));
}

TEST(JsonParse, FromStreamAndErrors) {
  std::istringstream ok(R"({"tests":[1,2,3]})");
  EXPECT_EQ(Json::parse(ok)["tests"].size(), 3u);
  std::istringstream bad("{ not json");
  EXPECT_THROW(Json::parse(bad), Json::Exception);
}

TEST(JsonAccess, TypeSafetyAndDefaults) {
  Json j = Json::parse(R"({"n":5,"s":"x"})");
  EXPECT_THROW(j["n"].get<std::string>(), Json::Exception);
  EXPECT_THROW(j["s"].get<int>(), Json::Exception);
  EXPECT_THROW(j["s"].get<bool>(), Json::Exception);
  const Json& c = j;
  EXPECT_THROW(c["missing"], Json::Exception);
  EXPECT_THROW(c.at("missing"), Json::Exception);
  EXPECT_EQ(c.value("n", 9), 5);
  EXPECT_EQ(c.value("absent", 9), 9);
  EXPECT_EQ(c.value("absent", "dflt"), "dflt");
  EXPECT_THROW(c.value("s", 0), Json::Exception);  // present but wrong type: not silently defaulted
  EXPECT_EQ(Json(5).value("k", 7), 7);             // non-object => default
  EXPECT_FALSE(Json(5).contains("k"));
  EXPECT_TRUE(c.contains("n"));
  EXPECT_THROW(Json(5)["k"], Json::Exception);
  EXPECT_THROW(Json(5).begin(), Json::Exception);
}

TEST(JsonBuild, OperatorsAndInitializerLists) {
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
  EXPECT_EQ(j.dump(), R"({"a":1,"b":"text","c":null,"d":["x","y"],"e":{},"f":[1,{"k":true}],"g":{"not_before":"2026","valid":true,"n":3.5}})");
  EXPECT_EQ(j["a"], 1);
  EXPECT_EQ(j["b"], "text");
  EXPECT_EQ(j["g"]["valid"], true);
  EXPECT_NE(j["a"], 2);
  Json single = {{"is_ca", false}};
  EXPECT_EQ(single.dump(), R"({"is_ca":false})");
  size_t sz = 77;
  long lg = -4;
  j["h"] = sz;
  j["i"] = lg;
  EXPECT_EQ(j["h"].get<size_t>(), 77u);
  EXPECT_EQ(j["i"].get<long>(), -4);
  EXPECT_THROW(Json(UINT64_MAX), Json::Exception);  // does not fit a JSON int64
}

TEST(JsonDump, PrettyFormat) {
  Json j = Json::parse(R"({"a":[1,2],"b":{"c":"d"},"e":[],"f":{}})");
  EXPECT_EQ(j.dump(2),
            "{\n  \"a\": [\n    1,\n    2\n  ],\n  \"b\": {\n    \"c\": \"d\"\n  },\n  \"e\": [],\n  \"f\": {}\n}");
}

TEST(JsonDump, EscapingAndInvalidUtf8Replacement) {
  Json j = std::string("q\"\\\b\f\n\r\t\x01\x1f");
  EXPECT_EQ(j.dump(), "\"q\\\"\\\\\\b\\f\\n\\r\\t\\u0001\\u001f\"");
  // Attacker-controlled bytes (e.g. from a certificate) can never produce invalid UTF-8 output.
  Json bad = std::string("ok\xFF\xC3\x28\xED\xA0\x80\xF0\x9F\x98");
  std::string out = bad.dump();
  EXPECT_NO_THROW(Json::parse(out));  // output is itself valid JSON / UTF-8
  EXPECT_NE(out.find("\xEF\xBF\xBD"), std::string::npos);
  EXPECT_EQ(Json("\xC3\xA9\xE2\x82\xAC").dump(), "\"\xC3\xA9\xE2\x82\xAC\"");  // valid UTF-8 is preserved
}

TEST(JsonDump, FloatsAndSpecialValues) {
  EXPECT_EQ(Json(1.0).dump(), "1.0");
  EXPECT_EQ(Json(0.1).dump(), "0.10000000000000001");  // %.17g: exact round-trip
  EXPECT_DOUBLE_EQ(Json::parse(Json(0.1).dump()).get<double>(), 0.1);
  EXPECT_EQ(Json(std::nan("")).dump(), "null");        // JSON has no NaN
  EXPECT_EQ(Json(INFINITY).dump(), "null");
}

TEST(JsonRoundTrip, ParseDumpParseIsStable) {
  const char* docs[] = {
      R"({"tests":[{"id":"x","algo":"sha256","msg_hex":"616263","outlen":32,"expected_hex":"ba78"}]})",
      R"([null,true,false,0,-1,1.5,"","\u00e9\ud83d\ude00",[],{},[[[]]],{"a":{"b":{"c":[1,2,{"d":null}]}}}])",
  };
  for (auto d : docs) {
    Json a = Json::parse(d);
    EXPECT_EQ(Json::parse(a.dump()), a);
    EXPECT_EQ(Json::parse(a.dump(4)), a);
    EXPECT_EQ(Json::parse(a.dump(4)).dump(), a.dump());
  }
}

TEST(JsonEquality, ObjectsAreOrderInsensitive) {
  EXPECT_EQ(Json::parse(R"({"a":1,"b":2})"), Json::parse(R"({"b":2,"a":1})"));
  EXPECT_NE(Json::parse(R"({"a":1})"), Json::parse(R"({"a":2})"));
  EXPECT_NE(Json::parse(R"({"a":1})"), Json::parse(R"({"a":1,"b":2})"));
  EXPECT_EQ(Json(1), Json(1.0));
  EXPECT_NE(Json("1"), Json(1));
}

// Mutation fuzzing: random byte edits of a valid document must either parse or throw
// Json::Exception - never crash, hang, or throw anything else. A parsed result must re-dump to valid JSON.
TEST(JsonFuzz, MutatedInputsNeverCrash) {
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
      EXPECT_NO_THROW(Json::parse(j.dump()));
    } catch (const Json::Exception&) {
      ++rejected;
    }
  }
  EXPECT_GT(rejected, 1000u);
  RecordProperty("parsed", static_cast<int>(parsed));
  RecordProperty("rejected", static_cast<int>(rejected));
}
