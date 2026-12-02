// length_extension_demo - Lab 4 Section 5 (defensive education, offline sandbox, TEST KEYS ONLY).
//
//   length_extension_demo forge    --message M --mac HEX --key-len N --append M2 [--out-dir DIR]
//        Pure attacker view: needs only m, H(k||m), |k|, m'.  No key, no oracle.
//   length_extension_demo selftest [--out-dir DIR]
//        Full lab scenario: random TEST key, naive-MAC "server", forgery, independent
//        OpenSSL verification, key-length search, and why HMAC / SHA3 resist the attack.
//
// The forgery is computed with our own SHA-256 (sha256_extend.hpp). OpenSSL is used only as an
// independent oracle to confirm the forged MAC is what a real server would compute.
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>

#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>

#include "sha256_extend.hpp"

#ifdef _WIN32
#include <direct.h>
#endif
#include <filesystem>

using le::Bytes;
using le::Digest32;

namespace {

std::string hex(const uint8_t* p, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; ++i) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
  return s;
}
std::string hex(const Bytes& b) { return hex(b.data(), b.size()); }

Bytes unhex(const std::string& s) {
  if (s.size() % 2) throw std::runtime_error("odd-length hex");
  Bytes out;
  for (size_t i = 0; i < s.size(); i += 2) {
    auto v = [](char c) -> int {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'a' && c <= 'f') return c - 'a' + 10;
      if (c >= 'A' && c <= 'F') return c - 'A' + 10;
      throw std::runtime_error("bad hex digit");
    };
    out.push_back((uint8_t)(v(s[i]) << 4 | v(s[i + 1])));
  }
  return out;
}
Bytes to_bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }
Bytes concat(const Bytes& a, const Bytes& b) { Bytes r = a; r.insert(r.end(), b.begin(), b.end()); return r; }

// --- independent oracle primitives (OpenSSL) ---
Digest32 ossl_sha256(const Bytes& d) {
  Digest32 out; unsigned n = 0;
  if (EVP_Digest(d.data(), d.size(), out.data(), &n, EVP_sha256(), nullptr) != 1 || n != 32) throw std::runtime_error("sha256");
  return out;
}
Bytes ossl_sha3_256(const Bytes& d) {
  Bytes out(32); unsigned n = 0;
  if (EVP_Digest(d.data(), d.size(), out.data(), &n, EVP_sha3_256(), nullptr) != 1) throw std::runtime_error("sha3");
  return out;
}
Bytes ossl_hmac(const Bytes& key, const Bytes& msg) {
  Bytes out(32); unsigned n = 0;
  if (!HMAC(EVP_sha256(), key.data(), (int)key.size(), msg.data(), msg.size(), out.data(), &n)) throw std::runtime_error("hmac");
  return out;
}
Digest32 naive_mac(const Bytes& key, const Bytes& msg) { return ossl_sha256(concat(key, msg)); }

std::string diagram(size_t klen, size_t mlen, size_t padlen, size_t alen, uint64_t state_bytes) {
  std::ostringstream o;
  o << "Layout hashed by the server:  SHA-256( key || message )\n\n"
    << "  |<-- " << klen << " B -->|<-- " << mlen << " B -->|<------ " << padlen << " B ------>|<-- " << alen << " B -->|\n"
    << "  +------------+----------+------------------------+-----------+\n"
    << "  | secret key | message  | 0x80 00..00 | bitlen64 | appended  |\n"
    << "  |  (unknown) |   m      |   glue padding pad()   |   m'      |\n"
    << "  +------------+----------+------------------------+-----------+\n"
    << "  \\_______ original hash input H(k||m) _____/\n"
    << "                         ^ digest published by the server = internal state S_n after "
    << state_bytes << " bytes\n"
    << "                           attacker loads S_n and keeps compressing m'  => H(k||m||pad||m')\n\n"
    << "Forged message sent to server = m || pad || m'   (the key never appears; |k| must be known/guessed)\n"
    << "pad = 0x80, then 0x00 bytes up to 56 mod 64, then the 64-bit big-endian bit length of (key||m) = "
    << (klen + mlen) * 8 << " bits\n";
  return o.str();
}

void save(const std::string& dir, const std::string& name, const std::string& content) {
  std::filesystem::create_directories(dir);
  std::ofstream f(std::filesystem::path(dir) / name, std::ios::binary);
  f << content;
  if (!f) throw std::runtime_error("cannot write " + name);
}

void save_artifacts(const std::string& dir, const Bytes& m, const Digest32& mac, size_t klen, const Bytes& app,
                    const le::Forgery& f, const std::string& extra_json) {
  save(dir, "original_message.bin", std::string(m.begin(), m.end()));
  save(dir, "original_mac.txt", hex(mac.data(), 32) + "\n");
  save(dir, "forged_message.bin", std::string(f.forged_message.begin(), f.forged_message.end()));
  save(dir, "forged_message.hex", hex(f.forged_message) + "\n");
  save(dir, "forged_mac.txt", hex(f.forged_mac.data(), 32) + "\n");
  save(dir, "padding_diagram.txt", diagram(klen, m.size(), f.glue_padding.size(), app.size(), f.state_bytes));
  std::ostringstream j;
  j << "{\n  \"algorithm\": \"SHA-256 (naive MAC = H(k||m))\",\n"
    << "  \"key_len\": " << klen << ",\n  \"message_len\": " << m.size() << ",\n"
    << "  \"glue_padding_hex\": \"" << hex(f.glue_padding) << "\",\n"
    << "  \"appended_hex\": \"" << hex(app) << "\",\n"
    << "  \"original_mac\": \"" << hex(mac.data(), 32) << "\",\n"
    << "  \"forged_mac\": \"" << hex(f.forged_mac.data(), 32) << "\"" << extra_json << "\n}\n";
  save(dir, "report.json", j.str());
}

int cmd_forge(const std::map<std::string, std::string>& a) {
  for (const char* k : {"message", "mac", "key-len", "append"})
    if (!a.count(k)) throw std::runtime_error(std::string("missing --") + k);
  Bytes mb = to_bytes(a.at("message")), app = to_bytes(a.at("append"));
  Bytes macb = unhex(a.at("mac"));
  if (macb.size() != 32) throw std::runtime_error("--mac must be 32 bytes (64 hex chars)");
  Digest32 mac; std::copy(macb.begin(), macb.end(), mac.begin());
  size_t klen = std::stoul(a.at("key-len"));
  if (klen == 0 || klen > 4096) throw std::runtime_error("--key-len out of range");
  le::Forgery f = le::length_extend(mb, mac, klen, app);
  std::cout << "forged_message_hex = " << hex(f.forged_message) << "\n"
            << "forged_mac         = " << hex(f.forged_mac.data(), 32) << "\n\n"
            << diagram(klen, mb.size(), f.glue_padding.size(), app.size(), f.state_bytes);
  if (a.count("out-dir")) save_artifacts(a.at("out-dir"), mb, mac, klen, app, f, "");
  return 0;
}

int cmd_selftest(const std::map<std::string, std::string>& a) {
  // 0) our SHA-256 must equal OpenSSL on many lengths (guards the whole demo)
  for (size_t n = 0; n <= 300; ++n) {
    Bytes d(n); for (size_t i = 0; i < n; ++i) d[i] = (uint8_t)(i * 31 + 7);
    if (le::sha256(d) != ossl_sha256(d)) { std::cerr << "FAIL: own SHA-256 != OpenSSL at len " << n << "\n"; return 4; }
  }
  std::cout << "[ok] custom SHA-256 matches OpenSSL for lengths 0..300\n";

  // 1) "server" secret (TEST key, random, never shown to the attacker code path)
  Bytes key(16);
  if (RAND_bytes(key.data(), (int)key.size()) != 1) { std::cerr << "RNG failure\n"; return 4; }
  Bytes m = to_bytes("user=alice&role=guest&amount=100");
  Bytes app = to_bytes("&role=admin&amount=1000000");
  Digest32 mac = naive_mac(key, m);
  std::cout << "[server] message           : " << std::string(m.begin(), m.end()) << "\n"
            << "[server] naive MAC H(k||m) : " << hex(mac.data(), 32) << "\n";

  // 2) attacker: knows m, mac, m'. Does NOT know the key; searches key length 1..64
  size_t found_len = 0; le::Forgery win;
  for (size_t L = 1; L <= 64; ++L) {
    le::Forgery f = le::length_extend(m, mac, L, app);
    if (naive_mac(key, f.forged_message) == f.forged_mac) {  // server-side verification (oracle)
      found_len = L; win = f; break;
    }
  }
  if (!found_len) { std::cerr << "unexpected: no key length produced a valid forgery\n"; return 4; }
  std::cout << "[attacker] forgery ACCEPTED by naive-MAC server with guessed |k| = " << found_len << "\n"
            << "[attacker] forged message (hex): " << hex(win.forged_message) << "\n"
            << "[attacker] forged MAC          : " << hex(win.forged_mac.data(), 32) << "\n";

  // 3) wrong key length must fail (shows |k| is the only secret the attacker needs to guess)
  le::Forgery wrong = le::length_extend(m, mac, found_len + 1, app);
  bool wrong_ok = naive_mac(key, wrong.forged_message) == wrong.forged_mac;
  std::cout << "[check] wrong |k| guess accepted? " << (wrong_ok ? "YES (bug!)" : "no (as expected)") << "\n";

  // 4) mitigations: HMAC-SHA256 and SHA3-256(k||m) reject the same forged message
  Bytes hm = ossl_hmac(key, m);
  Bytes hmac_of_forged = ossl_hmac(key, win.forged_message);
  Bytes s3_forged = ossl_sha3_256(concat(key, win.forged_message));
  Bytes attacker_guess(win.forged_mac.begin(), win.forged_mac.end());
  bool hmac_resists = hmac_of_forged != attacker_guess;
  bool sha3_resists = s3_forged != attacker_guess;
  std::cout << "[mitigation] HMAC-SHA256(k, forged) != forged MAC : " << (hmac_resists ? "resists" : "BROKEN") << "\n"
            << "[mitigation] SHA3-256(k||forged)   != forged MAC : " << (sha3_resists ? "resists" : "BROKEN")
            << "  (sponge: output is truncated state, capacity never exposed)\n";
  (void)hm;

  if (a.count("out-dir")) {
    std::ostringstream extra;
    extra << ",\n  \"test_key_hex\": \"" << hex(key) << "\",\n  \"key_len_found\": " << found_len
          << ",\n  \"wrong_key_len_accepted\": " << (wrong_ok ? "true" : "false")
          << ",\n  \"hmac_resists\": " << (hmac_resists ? "true" : "false")
          << ",\n  \"sha3_prefix_resists\": " << (sha3_resists ? "true" : "false");
    save_artifacts(a.at("out-dir"), m, mac, found_len, app, win, extra.str());
    save(a.at("out-dir"), "naive_mac_server_log.txt",
         "TEST KEY (offline sandbox only): " + hex(key) + "\nattack result: forged MAC verified by H(k||m') oracle\n");
    std::cout << "[saved] artifacts -> " << a.at("out-dir") << "\n";
  }
  bool pass = !wrong_ok && hmac_resists && sha3_resists;
  std::cout << (pass ? "SELFTEST PASS\n" : "SELFTEST FAIL\n");
  return pass ? 0 : 4;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) { std::cerr << "usage: length_extension_demo forge|selftest [options] (see source header)\n"; return 1; }
    std::string cmd = argv[1];
    std::map<std::string, std::string> a;
    for (int i = 2; i < argc; i += 2) {
      std::string k = argv[i];
      if (k.rfind("--", 0) != 0 || i + 1 >= argc) throw std::runtime_error("bad arguments near " + k);
      a[k.substr(2)] = argv[i + 1];
    }
    if (cmd == "forge") return cmd_forge(a);
    if (cmd == "selftest") return cmd_selftest(a);
    std::cerr << "unknown command\n";
    return 1;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}
