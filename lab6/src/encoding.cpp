#include "pq/encoding.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>

#if defined(_WIN32)
#  include <io.h>
#else
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

using namespace std;

namespace pq {

namespace fs = filesystem;

namespace {
fs::path to_path(const string& p) { return fs::u8path(p); }

string trim(const string& s) {
  size_t b = 0, e = s.size();
  while (b < e && isspace(static_cast<unsigned char>(s[b]))) ++b;
  while (e > b && isspace(static_cast<unsigned char>(s[e - 1]))) --e;
  return s.substr(b, e - b);
}

int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
int b64_val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}
}  // namespace

string to_hex(const Bytes& b) {
  static const char* d = "0123456789abcdef";
  string s;
  s.reserve(b.size() * 2);
  for (uint8_t v : b) {
    s.push_back(d[v >> 4]);
    s.push_back(d[v & 15]);
  }
  return s;
}

Bytes from_hex(const string& in) {
  const string s = trim(in);
  if (s.size() % 2 != 0) throw PqError(ExitCode::Usage, "hex input has odd length");
  Bytes out;
  out.reserve(s.size() / 2);
  for (size_t i = 0; i < s.size(); i += 2) {
    const int hi = hex_val(s[i]), lo = hex_val(s[i + 1]);
    if (hi < 0 || lo < 0) throw PqError(ExitCode::Usage, "hex input contains a non-hex character");
    out.push_back(static_cast<uint8_t>(hi * 16 + lo));
  }
  return out;
}

string to_base64(const Bytes& b) {
  string s;
  s.reserve((b.size() + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 2 < b.size(); i += 3) {
    const uint32_t v = (b[i] << 16) | (b[i + 1] << 8) | b[i + 2];
    s.push_back(kB64[(v >> 18) & 63]);
    s.push_back(kB64[(v >> 12) & 63]);
    s.push_back(kB64[(v >> 6) & 63]);
    s.push_back(kB64[v & 63]);
  }
  if (i + 1 == b.size()) {
    const uint32_t v = b[i] << 16;
    s.push_back(kB64[(v >> 18) & 63]);
    s.push_back(kB64[(v >> 12) & 63]);
    s += "==";
  } else if (i + 2 == b.size()) {
    const uint32_t v = (b[i] << 16) | (b[i + 1] << 8);
    s.push_back(kB64[(v >> 18) & 63]);
    s.push_back(kB64[(v >> 12) & 63]);
    s.push_back(kB64[(v >> 6) & 63]);
    s.push_back('=');
  }
  return s;
}

Bytes from_base64(const string& in) {
  string s;
  for (char c : in)  // line-wrapped base64 is fine; any other stray byte is not
    if (!isspace(static_cast<unsigned char>(c))) s.push_back(c);
  if (s.empty() || s.size() % 4 != 0) throw PqError(ExitCode::Usage, "base64 input has invalid length");
  size_t pad = 0;
  if (s[s.size() - 1] == '=') ++pad;
  if (s.size() >= 2 && s[s.size() - 2] == '=') ++pad;
  Bytes out;
  out.reserve(s.size() / 4 * 3);
  for (size_t i = 0; i < s.size(); i += 4) {
    int v[4];
    for (int j = 0; j < 4; ++j) {
      const char c = s[i + j];
      const bool last_block = (i + 4 == s.size());
      if (c == '=') {
        if (!last_block || j < 4 - static_cast<int>(pad)) throw PqError(ExitCode::Usage, "base64 padding in wrong position");
        v[j] = 0;
      } else {
        v[j] = b64_val(c);
        if (v[j] < 0) throw PqError(ExitCode::Usage, "base64 input contains an invalid character");
      }
    }
    const uint32_t w = (v[0] << 18) | (v[1] << 12) | (v[2] << 6) | v[3];
    out.push_back(static_cast<uint8_t>(w >> 16));
    out.push_back(static_cast<uint8_t>((w >> 8) & 255));
    out.push_back(static_cast<uint8_t>(w & 255));
  }
  if (pad == 1) {  // unused low bits must be zero (canonical encoding)
    if ((out.back() & 0xFF) != 0) throw PqError(ExitCode::Usage, "base64 input is not canonical");
    out.pop_back();
  } else if (pad == 2) {
    if (out[out.size() - 1] != 0 || out[out.size() - 2] != 0) throw PqError(ExitCode::Usage, "base64 input is not canonical");
    out.pop_back();
    out.pop_back();
  }
  return out;
}

bool is_valid_utf8(const string& s) {
  const auto* p = reinterpret_cast<const unsigned char*>(s.data());
  const size_t n = s.size();
  size_t i = 0;
  while (i < n) {
    const unsigned char c = p[i];
    if (c < 0x80) { ++i; continue; }
    size_t len;
    uint32_t cp;
    if (c >= 0xC2 && c <= 0xDF) { len = 2; cp = c & 0x1F; }
    else if (c >= 0xE0 && c <= 0xEF) { len = 3; cp = c & 0x0F; }
    else if (c >= 0xF0 && c <= 0xF4) { len = 4; cp = c & 0x07; }
    else return false;
    if (i + len > n) return false;
    for (size_t k = 1; k < len; ++k) {
      if ((p[i + k] & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (p[i + k] & 0x3F);
    }
    if (len == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) return false;
    if (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)) return false;
    i += len;
  }
  return true;
}

Bytes read_file(const string& path, size_t max_bytes) {
  ifstream f(to_path(path), ios::binary);
  if (!f) throw PqError(ExitCode::Io, "cannot open '" + path + "' for reading");
  f.seekg(0, ios::end);
  const streamoff size = f.tellg();
  if (size < 0) throw PqError(ExitCode::Io, "cannot determine size of '" + path + "'");
  if (static_cast<size_t>(size) > max_bytes) throw PqError(ExitCode::Io, "'" + path + "' is too large");
  f.seekg(0, ios::beg);
  Bytes data(static_cast<size_t>(size));
  if (size > 0) f.read(reinterpret_cast<char*>(data.data()), size);
  if (!f) throw PqError(ExitCode::Io, "short read on '" + path + "'");
  return data;
}

void write_file(const string& path, const Bytes& data, bool private_file, bool overwrite) {
  const fs::path p = to_path(path);
  error_code ec;
  if (!overwrite && fs::exists(p, ec))
    throw PqError(ExitCode::Io, "'" + path + "' already exists (use --force to overwrite)");
#if !defined(_WIN32)
  if (private_file) {
    const int fd = ::open(p.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) throw PqError(ExitCode::Io, "cannot create '" + path + "'");
    ::fchmod(fd, 0600);
    size_t off = 0;
    while (off < data.size()) {
      const ssize_t w = ::write(fd, data.data() + off, data.size() - off);
      if (w <= 0) { ::close(fd); throw PqError(ExitCode::Io, "write failed on '" + path + "'"); }
      off += static_cast<size_t>(w);
    }
    ::close(fd);
    return;
  }
#else
  (void)private_file;  // Windows: ACLs are inherited from the directory; documented limitation.
#endif
  ofstream f(p, ios::binary | ios::trunc);
  if (!f) throw PqError(ExitCode::Io, "cannot create '" + path + "'");
  if (!data.empty()) f.write(reinterpret_cast<const char*>(data.data()), static_cast<streamsize>(data.size()));
  f.flush();
  if (!f) throw PqError(ExitCode::Io, "write failed on '" + path + "'");
}

}  // namespace pq
