#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <istream>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace lab4 {

class Json {
 public:
  struct Exception : std::runtime_error {
    using std::runtime_error::runtime_error;
  };
  enum class Type { Null, Bool, Int, Float, String, Array, Object };

  static constexpr int kMaxDepth = 128;
  static constexpr size_t kMaxInput = (size_t)64 << 20;  // 64 MiB

  // ---- construction ---------------------------------------------------
  Json() = default;
  Json(std::nullptr_t) {}
  Json(bool b) : t_(Type::Bool), b_(b) {}
  template <class T, std::enable_if_t<std::is_integral<T>::value && !std::is_same<T, bool>::value, int> = 0>
  Json(T v) : t_(Type::Int) {
    if (std::is_unsigned<T>::value && static_cast<uint64_t>(v) > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
      throw Exception("integer too large for JSON value");
    i_ = static_cast<int64_t>(v);
  }
  template <class T, std::enable_if_t<std::is_floating_point<T>::value, int> = 0>
  Json(T v) : t_(Type::Float), d_(static_cast<double>(v)) {}
  Json(const char* s) : t_(Type::String), s_(s ? s : "") {}
  Json(std::string s) : t_(Type::String), s_(std::move(s)) {}
  Json(const std::vector<std::string>& v) : t_(Type::Array) {
    for (const auto& s : v) arr_.emplace_back(s);
  }
  // Object from {{"key", value}, ...}
  Json(std::initializer_list<std::pair<std::string, Json>> l) : t_(Type::Object) {
    for (const auto& kv : l) set(kv.first, kv.second);
  }

  static Json object() { Json j; j.t_ = Type::Object; return j; }
  static Json array() { Json j; j.t_ = Type::Array; return j; }

  // ---- inspection -----------------------------------------------------
  Type type() const { return t_; }
  bool is_null() const { return t_ == Type::Null; }
  bool is_bool() const { return t_ == Type::Bool; }
  bool is_number() const { return t_ == Type::Int || t_ == Type::Float; }
  bool is_string() const { return t_ == Type::String; }
  bool is_array() const { return t_ == Type::Array; }
  bool is_object() const { return t_ == Type::Object; }
  size_t size() const {
    switch (t_) {
      case Type::Null: return 0;
      case Type::Array: return arr_.size();
      case Type::Object: return vals_.size();
      default: return 1;
    }
  }
  bool empty() const { return (t_ == Type::Null) || ((t_ == Type::Array || t_ == Type::Object) && size() == 0); }

  // ---- element access -------------------------------------------------
  Json& operator[](const std::string& key) {  // null -> object; inserts missing key
    if (t_ == Type::Null) t_ = Type::Object;
    if (t_ != Type::Object) throw Exception("operator[](key) on a non-object value");
    if (Json* p = find(key)) return *p;
    keys_.push_back(key);
    vals_.emplace_back();
    return vals_.back();
  }
  const Json& operator[](const std::string& key) const { return at(key); }
  const Json& at(const std::string& key) const {
    if (t_ != Type::Object) throw Exception("at(key) on a non-object value");
    if (const Json* p = find(key)) return *p;
    throw Exception("key not found: " + key);
  }
  Json& at(const std::string& key) {
    return const_cast<Json&>(static_cast<const Json&>(*this).at(key));
  }
  bool contains(const std::string& key) const { return t_ == Type::Object && find(key) != nullptr; }

  // Returns def if this is not an object or the key is absent; throws if present with the wrong type.
  template <class T>
  T value(const std::string& key, const T& def) const {
    if (t_ != Type::Object) return def;
    const Json* p = find(key);
    return p ? p->template get<T>() : def;
  }
  std::string value(const std::string& key, const char* def) const { return value<std::string>(key, std::string(def)); }

  void push_back(Json v) {
    if (t_ == Type::Null) t_ = Type::Array;
    if (t_ != Type::Array) throw Exception("push_back on a non-array value");
    arr_.push_back(std::move(v));
  }
  // Range-for over array elements.
  std::vector<Json>::const_iterator begin() const { need_array(); return arr_.begin(); }
  std::vector<Json>::const_iterator end() const { need_array(); return arr_.end(); }
  std::vector<Json>::iterator begin() { need_array(); return arr_.begin(); }
  std::vector<Json>::iterator end() { need_array(); return arr_.end(); }

  template <class T>
  T get() const {
    if constexpr (std::is_same<T, bool>::value) {
      if (t_ != Type::Bool) throw Exception("value is not a boolean");
      return b_;
    } else if constexpr (std::is_same<T, std::string>::value) {
      if (t_ != Type::String) throw Exception("value is not a string");
      return s_;
    } else if constexpr (std::is_integral<T>::value) {
      if (t_ != Type::Int) throw Exception("value is not an integer");
      if constexpr (std::is_unsigned<T>::value) {
        if (i_ < 0 || static_cast<uint64_t>(i_) > static_cast<uint64_t>(std::numeric_limits<T>::max()))
          throw Exception("integer out of range");
      } else {
        if (i_ < static_cast<int64_t>(std::numeric_limits<T>::min()) ||
            i_ > static_cast<int64_t>(std::numeric_limits<T>::max()))
          throw Exception("integer out of range");
      }
      return static_cast<T>(i_);
    } else if constexpr (std::is_floating_point<T>::value) {
      if (t_ == Type::Int) return static_cast<T>(i_);
      if (t_ != Type::Float) throw Exception("value is not a number");
      return static_cast<T>(d_);
    } else {
      static_assert(sizeof(T) == 0, "Json::get<T>: unsupported type");
    }
  }

  // ---- comparison -----------------------------------------------------
  friend bool operator==(const Json& a, const Json& b) {
    if (a.is_number() && b.is_number()) {
      if (a.t_ == Type::Int && b.t_ == Type::Int) return a.i_ == b.i_;
      return a.num() == b.num();
    }
    if (a.t_ != b.t_) return false;
    switch (a.t_) {
      case Type::Null: return true;
      case Type::Bool: return a.b_ == b.b_;
      case Type::String: return a.s_ == b.s_;
      case Type::Array: return a.arr_ == b.arr_;
      case Type::Object: {
        if (a.keys_.size() != b.keys_.size()) return false;
        for (size_t i = 0; i < a.keys_.size(); ++i) {
          const Json* o = b.find(a.keys_[i]);
          if (!o || !(*o == a.vals_[i])) return false;
        }
        return true;
      }
      default: return false;
    }
  }
  friend bool operator!=(const Json& a, const Json& b) { return !(a == b); }

  // ---- serialisation --------------------------------------------------
  // indent < 0: compact; otherwise pretty-print with `indent` spaces per level.
  std::string dump(int indent = -1) const {
    std::string out;
    dump_to(out, indent, 0);
    return out;
  }
  friend std::ostream& operator<<(std::ostream& os, const Json& j) { return os << j.dump(); }

  // ---- parsing (throws Json::Exception, never returns a partial document) ----
  static Json parse(const std::string& text) {
    Parser ps{text.data(), text.data() + text.size(), text.data(), 0};
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
      ps.p += 3;  // tolerate a UTF-8 BOM (written by some Windows editors)
    Json v = ps.value();
    ps.ws();
    if (ps.p != ps.end) ps.fail("unexpected characters after the JSON value");
    return v;
  }
  static Json parse(std::istream& in) {
    std::string text;
    char buf[65536];
    while (in.read(buf, sizeof buf) || in.gcount() > 0) {
      text.append(buf, static_cast<size_t>(in.gcount()));
      if (text.size() > kMaxInput) throw Exception("JSON input exceeds the size limit");
    }
    if (in.bad()) throw Exception("I/O error while reading JSON");
    return parse(text);
  }

 private:
  Type t_ = Type::Null;
  bool b_ = false;
  int64_t i_ = 0;
  double d_ = 0.0;
  std::string s_;
  std::vector<Json> arr_;
  std::vector<std::string> keys_;  // object: parallel arrays keep insertion order
  std::vector<Json> vals_;

  double num() const { return t_ == Type::Int ? static_cast<double>(i_) : d_; }
  void need_array() const {
    if (t_ != Type::Array) throw Exception("iteration is only supported over arrays");
  }
  const Json* find(const std::string& key) const {
    for (size_t i = 0; i < keys_.size(); ++i)
      if (keys_[i] == key) return &vals_[i];
    return nullptr;
  }
  Json* find(const std::string& key) { return const_cast<Json*>(static_cast<const Json&>(*this).find(key)); }
  void set(const std::string& key, const Json& v) { (*this)[key] = v; }

  // ---- UTF-8 -----------------------------------------------------------
  // Length (1-4) of the valid UTF-8 sequence at p, or 0 if invalid/truncated (RFC 3629, no surrogates/overlongs).
  static size_t utf8_len(const unsigned char* p, const unsigned char* end) {
    unsigned char c = p[0];
    auto cont = [&](size_t k, unsigned char lo = 0x80, unsigned char hi = 0xBF) {
      return p + k < end && p[k] >= (k == 1 ? lo : 0x80) && p[k] <= (k == 1 ? hi : 0xBF);
    };
    if (c < 0x80) return 1;
    if (c >= 0xC2 && c <= 0xDF) return cont(1) ? 2 : 0;
    if (c == 0xE0) return (cont(1, 0xA0, 0xBF) && cont(2)) ? 3 : 0;
    if (c == 0xED) return (cont(1, 0x80, 0x9F) && cont(2)) ? 3 : 0;
    if (c >= 0xE1 && c <= 0xEF) return (cont(1) && cont(2)) ? 3 : 0;
    if (c == 0xF0) return (cont(1, 0x90, 0xBF) && cont(2) && cont(3)) ? 4 : 0;
    if (c >= 0xF1 && c <= 0xF3) return (cont(1) && cont(2) && cont(3)) ? 4 : 0;
    if (c == 0xF4) return (cont(1, 0x80, 0x8F) && cont(2) && cont(3)) ? 4 : 0;
    return 0;
  }
  static void append_utf8(std::string& o, uint32_t cp) {
    if (cp < 0x80) o += static_cast<char>(cp);
    else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) {
      o += static_cast<char>(0xE0 | (cp >> 12)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      o += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      o += static_cast<char>(0xF0 | (cp >> 18)); o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
      o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F));
    }
  }

  // ---- dump ------------------------------------------------------------
  static void dump_string(std::string& o, const std::string& s) {
    o += '"';
    const unsigned char* b = reinterpret_cast<const unsigned char*>(s.data());
    const unsigned char* e = b + s.size();
    for (const unsigned char* p = b; p < e;) {
      unsigned char c = *p;
      if (c < 0x80) {
        switch (c) {
          case '"': o += "\\\""; break;
          case '\\': o += "\\\\"; break;
          case '\b': o += "\\b"; break;
          case '\f': o += "\\f"; break;
          case '\n': o += "\\n"; break;
          case '\r': o += "\\r"; break;
          case '\t': o += "\\t"; break;
          default:
            if (c < 0x20) { char u[8]; std::snprintf(u, sizeof u, "\\u%04x", c); o += u; }
            else o += static_cast<char>(c);
        }
        ++p;
        continue;
      }
      size_t n = utf8_len(p, e);
      if (n == 0) { o += "\xEF\xBF\xBD"; ++p; }  // U+FFFD replacement for invalid bytes
      else { o.append(reinterpret_cast<const char*>(p), n); p += n; }
    }
    o += '"';
  }
  static void newline(std::string& o, int indent, int level) {
    if (indent < 0) return;
    o += '\n';
    o.append(static_cast<size_t>(indent) * static_cast<size_t>(level), ' ');
  }
  void dump_to(std::string& o, int indent, int level) const {
    switch (t_) {
      case Type::Null: o += "null"; break;
      case Type::Bool: o += b_ ? "true" : "false"; break;
      case Type::Int: o += std::to_string(i_); break;
      case Type::Float: {
        if (!std::isfinite(d_)) { o += "null"; break; }  // JSON has no NaN/Infinity
        char buf[40];
        std::snprintf(buf, sizeof buf, "%.17g", d_);
        std::string s = buf;
        if (s.find_first_of(".eE") == std::string::npos) s += ".0";
        o += s;
        break;
      }
      case Type::String: dump_string(o, s_); break;
      case Type::Array:
        if (arr_.empty()) { o += "[]"; break; }
        o += '[';
        for (size_t i = 0; i < arr_.size(); ++i) {
          if (i) o += ',';
          newline(o, indent, level + 1);
          arr_[i].dump_to(o, indent, level + 1);
        }
        newline(o, indent, level);
        o += ']';
        break;
      case Type::Object:
        if (keys_.empty()) { o += "{}"; break; }
        o += '{';
        for (size_t i = 0; i < keys_.size(); ++i) {
          if (i) o += ',';
          newline(o, indent, level + 1);
          dump_string(o, keys_[i]);
          o += indent < 0 ? ":" : ": ";
          vals_[i].dump_to(o, indent, level + 1);
        }
        newline(o, indent, level);
        o += '}';
        break;
    }
  }

  // ---- parser ----------------------------------------------------------
  struct Parser {
    const char* p;
    const char* end;
    const char* begin;
    int depth;

    [[noreturn]] void fail(const std::string& msg) const {
      throw Exception("JSON parse error at byte " + std::to_string(p - begin) + ": " + msg);
    }
    void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p; }
    void expect(char c, const char* what) {
      if (p >= end || *p != c) fail(std::string("expected ") + what);
      ++p;
    }

    Json value() {
      ws();
      if (p >= end) fail("unexpected end of input");
      if (++depth > kMaxDepth) fail("nesting too deep");
      Json v;
      switch (*p) {
        case '{': v = object(); break;
        case '[': v = array(); break;
        case '"': v = Json(string()); break;
        case 't': literal("true"); v = Json(true); break;
        case 'f': literal("false"); v = Json(false); break;
        case 'n': literal("null"); v = Json(); break;
        default:
          if (*p == '-' || (*p >= '0' && *p <= '9')) v = number();
          else fail("unexpected character");
      }
      --depth;
      return v;
    }
    void literal(const char* lit) {
      size_t n = std::char_traits<char>::length(lit);
      if (static_cast<size_t>(end - p) < n || std::string(p, n) != lit) fail("invalid literal");
      p += n;
    }
    Json object() {
      ++p;  // '{'
      Json o = Json::object();
      std::unordered_set<std::string> seen;
      ws();
      if (p < end && *p == '}') { ++p; return o; }
      for (;;) {
        ws();
        if (p >= end || *p != '"') fail("expected string key");
        std::string k = string();
        if (!seen.insert(k).second) fail("duplicate object key '" + k + "'");
        ws();
        expect(':', "':'");
        Json v = value();
        o.keys_.push_back(std::move(k));
        o.vals_.push_back(std::move(v));
        ws();
        if (p < end && *p == ',') { ++p; continue; }  // a following '}' is rejected by the key check above
        if (p < end && *p == '}') { ++p; return o; }
        fail("expected ',' or '}'");
      }
    }
    Json array() {
      ++p;  // '['
      Json a = Json::array();
      ws();
      if (p < end && *p == ']') { ++p; return a; }
      for (;;) {
        a.arr_.push_back(value());
        ws();
        if (p < end && *p == ',') { ++p; continue; }
        if (p < end && *p == ']') { ++p; return a; }
        fail("expected ',' or ']'");
      }
    }
    uint32_t hex4() {
      if (end - p < 4) fail("truncated \\u escape");
      uint32_t v = 0;
      for (int i = 0; i < 4; ++i, ++p) {
        char c = *p;
        v <<= 4;
        if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
        else fail("invalid hex digit in \\u escape");
      }
      return v;
    }
    std::string string() {
      ++p;  // opening quote
      std::string s;
      for (;;) {
        if (p >= end) fail("unterminated string");
        unsigned char c = static_cast<unsigned char>(*p);
        if (c == '"') { ++p; return s; }
        if (c < 0x20) fail("raw control character in string");
        if (c == '\\') {
          ++p;
          if (p >= end) fail("unterminated escape");
          char e = *p++;
          switch (e) {
            case '"': s += '"'; break;
            case '\\': s += '\\'; break;
            case '/': s += '/'; break;
            case 'b': s += '\b'; break;
            case 'f': s += '\f'; break;
            case 'n': s += '\n'; break;
            case 'r': s += '\r'; break;
            case 't': s += '\t'; break;
            case 'u': {
              uint32_t cp = hex4();
              if (cp >= 0xD800 && cp <= 0xDBFF) {  // high surrogate: must be followed by \uDC00-DFFF
                if (end - p < 2 || p[0] != '\\' || p[1] != 'u') fail("unpaired high surrogate");
                p += 2;
                uint32_t lo = hex4();
                if (lo < 0xDC00 || lo > 0xDFFF) fail("invalid low surrogate");
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
              } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                fail("unpaired low surrogate");
              }
              append_utf8(s, cp);
              break;
            }
            default: fail("invalid escape sequence");
          }
          continue;
        }
        if (c >= 0x80) {
          size_t n = utf8_len(reinterpret_cast<const unsigned char*>(p), reinterpret_cast<const unsigned char*>(end));
          if (n == 0) fail("invalid UTF-8 in string");
          s.append(p, n);
          p += n;
        } else {
          s += static_cast<char>(c);
          ++p;
        }
      }
    }
    Json number() {
      const char* start = p;
      bool neg = false, is_float = false;
      if (*p == '-') { neg = true; ++p; }
      if (p >= end) fail("incomplete number");
      if (*p == '0') {
        ++p;
        if (p < end && *p >= '0' && *p <= '9') fail("leading zeros are not allowed");
      } else if (*p >= '1' && *p <= '9') {
        while (p < end && *p >= '0' && *p <= '9') ++p;
      } else fail("invalid number");
      if (p < end && *p == '.') {
        is_float = true;
        ++p;
        if (p >= end || *p < '0' || *p > '9') fail("digits required after decimal point");
        while (p < end && *p >= '0' && *p <= '9') ++p;
      }
      if (p < end && (*p == 'e' || *p == 'E')) {
        is_float = true;
        ++p;
        if (p < end && (*p == '+' || *p == '-')) ++p;
        if (p >= end || *p < '0' || *p > '9') fail("digits required in exponent");
        while (p < end && *p >= '0' && *p <= '9') ++p;
      }
      std::string tok(start, p);
      if (!is_float) {  // exact int64 if it fits, otherwise fall through to double
        uint64_t acc = 0;
        bool overflow = false;
        for (size_t i = neg ? 1 : 0; i < tok.size(); ++i) {
          uint64_t d = static_cast<uint64_t>(tok[i] - '0');
          if (acc > (std::numeric_limits<uint64_t>::max() - d) / 10) { overflow = true; break; }
          acc = acc * 10 + d;
        }
        uint64_t lim = static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + (neg ? 1u : 0u);
        if (!overflow && acc <= lim)
          return Json(neg ? static_cast<int64_t>(0 - acc) : static_cast<int64_t>(acc));
      }
      double d = std::strtod(tok.c_str(), nullptr);  // "C" locale: program never calls setlocale
      if (!std::isfinite(d)) fail("number out of range");
      return Json(d);
    }
  };
};

}  // namespace lab4
