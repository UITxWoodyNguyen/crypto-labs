// pqbench - raw-sample benchmark engine for Lab 6.
//
// Protocol: warm-up 1-2 s per case, blocks of ~1,000 operations for small/medium sizes
// (bounded by max_block_bytes for 1 MiB / 8 MiB payloads), N >= 30 independent timed blocks per case.
// Synthetic message bytes use fixed-seed xorshift64 (0x9e3779b97f4a7c15); keys / randomness NEVER do.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <openssl/evp.h>

#include "build_info.hpp"
#include "pq/common.hpp"
#include "pq/dsa.hpp"
#include "pq/json.hpp"
#include "pq/kem.hpp"
#include "pq/keys.hpp"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <psapi.h>
#elif defined(__linux__)
#  include <sys/resource.h>
#  include <sys/utsname.h>
#else
#  include <sys/resource.h>
#endif

using namespace std;
using namespace pq;
using Clock = chrono::steady_clock;

namespace {

volatile uint64_t g_sink = 0;
inline void sink(const Bytes& b) { g_sink = g_sink + b.size() + (b.empty() ? 0 : b[0]); }

struct Cfg {
  vector<Algo> algos = all_algos();
  vector<size_t> sizes = {1024, 16384, 1048576, 8388608};
  int runs = 30, keygen_runs = 30;
  double warmup_sec = 1.5;
  size_t block_ops = 1000, max_block_bytes = 64u * 1024u * 1024u;
  uint64_t seed = 0x9e3779b97f4a7c15ULL;
  string out, algo_one = "mldsa-44";
  size_t iters = 2000;
};

double secs(Clock::duration d) { return chrono::duration<double>(d).count(); }
double nanos(Clock::duration d) { return chrono::duration<double, nano>(d).count(); }

string now_iso() {
  time_t t = time(nullptr);
  tm tm_val{};
#if defined(_WIN32)
  gmtime_s(&tm_val, &t);
#else
  gmtime_r(&t, &tm_val);
#endif
  char buf[32];
  strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm_val);
  return buf;
}

string hex_u64(uint64_t v) {
  ostringstream oss;
  oss << "0x" << hex << v;
  return oss.str();
}

string trim_str(string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
  size_t i = 0;
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
  return s.substr(i);
}

#if defined(_WIN32)
string detect_cpu_model() {
  HKEY hk = nullptr;
  char buf[256] = {};
  DWORD sz = sizeof(buf);
  if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
    if (RegQueryValueExA(hk, "ProcessorNameString", nullptr, nullptr, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS) {
      RegCloseKey(hk);
      return trim_str(buf);
    }
    RegCloseKey(hk);
  }
  return "unknown";
}

double detect_ram_gib() {
  MEMORYSTATUSEX st{};
  st.dwLength = sizeof(st);
  if (GlobalMemoryStatusEx(&st)) return static_cast<double>(st.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
  return 0.0;
}

string detect_power_plan() {
  FILE* fp = _popen("powercfg /getactivescheme", "r");
  if (!fp) return "unknown";
  char buf[512] = {};
  string line;
  if (fgets(buf, sizeof(buf), fp)) line = trim_str(buf);
  _pclose(fp);
  return line.empty() ? "unknown" : line;
}

string detect_os_version() {
  HKEY hk = nullptr;
  char prod[128] = {}, build[64] = {};
  DWORD ps = sizeof(prod), bs = sizeof(build);
  if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
    RegQueryValueExA(hk, "ProductName", nullptr, nullptr, reinterpret_cast<LPBYTE>(prod), &ps);
    RegQueryValueExA(hk, "CurrentBuild", nullptr, nullptr, reinterpret_cast<LPBYTE>(build), &bs);
    RegCloseKey(hk);
    if (prod[0] != '\0') return string(prod) + (build[0] != '\0' ? string(" (Build ") + build + ")" : "");
  }
  return "Windows";
}

string detect_storage_type() {
  FILE* fp = _popen("powershell -NoProfile -Command \"(Get-PhysicalDisk | Select-Object -First 1 -ExpandProperty MediaType)\"", "r");
  if (!fp) return "unknown";
  char buf[128] = {};
  string out;
  if (fgets(buf, sizeof(buf), fp)) out = trim_str(buf);
  _pclose(fp);
  return out.empty() ? "unknown" : out;
}
#elif defined(__linux__)
string read_first_match(const char* path, const char* prefix) {
  ifstream f(path);
  string line;
  while (getline(f, line)) {
    if (line.rfind(prefix, 0) == 0) {
      auto colon = line.find(':');
      if (colon != string::npos) return trim_str(line.substr(colon + 1));
    }
  }
  return "";
}

string detect_cpu_model() {
  string m = read_first_match("/proc/cpuinfo", "model name");
  return m.empty() ? "unknown" : m;
}

double detect_ram_gib() {
  string v = read_first_match("/proc/meminfo", "MemTotal");
  if (v.empty()) return 0.0;
  try {
    const double kib = stod(v);
    return kib / (1024.0 * 1024.0);
  } catch (...) {
    return 0.0;
  }
}

string detect_power_plan() {
  ifstream f("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");
  string line;
  if (getline(f, line)) return trim_str(line);
  return "unknown";
}

string detect_os_version() {
  ifstream f("/etc/os-release");
  string line;
  while (getline(f, line)) {
    if (line.rfind("PRETTY_NAME=", 0) == 0) {
      string v = line.substr(12);
      if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
      return v;
    }
  }
  struct utsname u{};
  if (uname(&u) == 0) return string(u.sysname) + " " + u.release;
  return "Linux";
}

string detect_storage_type() {
  FILE* fp = popen("lsblk -d -o NAME,ROTA,TYPE -n 2>/dev/null | head -n 3", "r");
  if (!fp) return "unknown";
  char buf[256] = {};
  string acc;
  while (fgets(buf, sizeof(buf), fp)) {
    if (!acc.empty()) acc += "; ";
    acc += trim_str(buf);
  }
  pclose(fp);
  return acc.empty() ? "unknown" : acc;
}
#else
string detect_cpu_model() { return "unknown"; }
double detect_ram_gib() { return 0.0; }
string detect_power_plan() { return "unknown"; }
string detect_os_version() { return "unknown"; }
string detect_storage_type() { return "unknown"; }
#endif

uint64_t peak_rss_kib() {
#if defined(_WIN32)
  PROCESS_MEMORY_COUNTERS pmc{};
  if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) return static_cast<uint64_t>(pmc.PeakWorkingSetSize / 1024);
  return 0;
#else
  struct rusage ru{};
  getrusage(RUSAGE_SELF, &ru);
#  if defined(__APPLE__)
  return static_cast<uint64_t>(ru.ru_maxrss / 1024);
#  else
  return static_cast<uint64_t>(ru.ru_maxrss);
#  endif
#endif
}

// Identical fixed-seed xorshift64 across Windows and Linux (NEVER for keys/nonces).
Bytes synth(size_t n, uint64_t seed) {
  uint64_t x = seed ? seed : 0x9e3779b97f4a7c15ULL;
  Bytes b(n);
  for (size_t i = 0; i < n; i += 8) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    for (size_t j = 0; j < 8 && i + j < n; ++j) b[i + j] = static_cast<uint8_t>(x >> (8 * j));
  }
  return b;
}

template <class F>
vector<double> measure(F&& op, size_t ops, int runs, double warm) {
  const auto w0 = Clock::now();
  do { op(); } while (secs(Clock::now() - w0) < warm);
  vector<double> s;
  s.reserve(static_cast<size_t>(runs));
  for (int r = 0; r < runs; ++r) {
    const auto t0 = Clock::now();
    for (size_t i = 0; i < ops; ++i) op();
    s.push_back(nanos(Clock::now() - t0) / static_cast<double>(ops));
  }
  return s;
}

size_t ops_for(const Cfg& c, size_t bytes) {
  return max<size_t>(1, min<size_t>(c.block_ops, c.max_block_bytes / max<size_t>(1, bytes)));
}

Json make_case(const string& algo, const string& hash, const string& op, size_t bytes, size_t ops, const vector<double>& s) {
  Json j = Json::object();
  j["algo"] = algo;
  j["hash"] = hash;
  j["op"] = op;
  j["msg_bytes"] = bytes;
  j["ops_per_block"] = ops;
  j["runs"] = s.size();
  j["samples_ns"] = Json(s);
  return j;
}

vector<string> split(const string& s, char sep = ',') {
  vector<string> out;
  stringstream ss(s);
  string tok;
  while (getline(ss, tok, sep))
    if (!tok.empty()) out.push_back(tok);
  return out;
}

Bytes xof_hash(const char* name, const Bytes& in, size_t outlen) {  // hash-only baseline (SHA-256 / SHAKE-256)
  static const uint8_t zero = 0;
  EVP_MD* md = EVP_MD_fetch(nullptr, name, nullptr);
  EVP_MD_CTX* c = EVP_MD_CTX_new();
  Bytes out(outlen);
  bool ok = md && c && EVP_DigestInit_ex(c, md, nullptr) == 1 && EVP_DigestUpdate(c, in.empty() ? &zero : in.data(), in.size()) == 1;
  if (ok) {
    if (string(name) == "SHAKE-256") ok = EVP_DigestFinalXOF(c, out.data(), outlen) == 1;
    else { unsigned int n = 0; ok = EVP_DigestFinal_ex(c, out.data(), &n) == 1; }
  }
  EVP_MD_CTX_free(c);
  EVP_MD_free(md);
  if (!ok) throw PqError(ExitCode::Internal, "baseline hash failed");
  return out;
}

Json build_meta(const Cfg& c) {
#if defined(_WIN32)
  const char* os = "Windows";
#elif defined(__APPLE__)
  const char* os = "macOS";
#else
  const char* os = "Linux";
#endif
  Json cfg = Json::object();
  cfg["runs"] = c.runs;
  cfg["keygen_runs"] = c.keygen_runs;
  cfg["warmup_sec"] = c.warmup_sec;
  cfg["block_ops"] = c.block_ops;
  cfg["max_block_bytes"] = c.max_block_bytes;
  cfg["seed_synthetic_data_only"] = hex_u64(c.seed);

  Json m = Json::object();
  m["schema"] = "sigbench-v2";
  m["lab"] = "lab6";
  m["timestamp_utc"] = now_iso();
  m["os"] = os;
  m["os_version"] = detect_os_version();
  m["cpu_model"] = detect_cpu_model();
  m["logical_cpus"] = thread::hardware_concurrency();
  m["ram_gib"] = detect_ram_gib();
  m["storage_type"] = detect_storage_type();
  m["power_plan_or_governor"] = detect_power_plan();
  m["compiler"] = string(build::kCompilerId) + " " + build::kCompilerVersion;
  m["build_type"] = build::kBuildType;
  m["cxx_flags"] = build::kCxxFlags;
  m["openssl"] = openssl_version_string();
  m["config"] = cfg;
  return m;
}

void write_doc(const Json& doc, const Cfg& c) {
  const string text = doc.dump(1);
  if (c.out.empty()) cout << text << "\n";
  else ofstream(c.out, ios::binary) << text << "\n";
}

int cmd_run(const Cfg& c) {
  require_pq_support();
  Json doc = Json::object();
  doc["meta"] = build_meta(c);
  Json cases = Json::array(), sizes = Json::object(), rss = Json::object();

  bool any_dsa = false;
  for (Algo a : c.algos) any_dsa = any_dsa || is_signature(a);
  if (any_dsa)  // hash-only baselines: SHA-256 (Lab 5 comparison) and SHAKE-256 (what ML-DSA hashes the message with)
    for (const char* h : {"SHA256", "SHAKE-256"})
      for (size_t n : c.sizes) {
        const Bytes msg = synth(n, c.seed ^ n);
        const size_t ops = ops_for(c, n);
        cerr << "[hash " << h << "] " << n << " B\n";
        const string label = string(h) == "SHA256" ? "sha256" : "shake256";
        cases.push_back(make_case("none", label, "hash", n, ops, measure([&] { sink(xof_hash(h, msg, 64)); }, ops, c.runs, c.warmup_sec)));
      }

  for (Algo a : c.algos) {
    const string an = algo_name(a);
    cerr << "[" << an << "] keygen\n";
    cases.push_back(make_case(an, "none", "keygen", 0, c.block_ops,
                              measure([&] { PKey k = generate_key(a); g_sink = g_sink + 1; }, c.block_ops, c.keygen_runs, c.warmup_sec)));
    const PKey key = generate_key(a);
    Json sz = Json::object();
    sz["raw_public_key_bytes"] = raw_public_key(key).size();
    sz["raw_private_key_bytes"] = raw_private_key(key).size();
    sz["public_key_spki_der_bytes"] = encode_public_key(key, KeyFormat::Der).size();
    sz["private_key_pkcs8_der_bytes"] = encode_private_key(key, KeyFormat::Der).size();
    sz["public_key_pem_bytes"] = encode_public_key(key, KeyFormat::Pem).size();
    if (is_signature(a)) {
      sz["raw_signature_bytes"] = info(a).output;
      for (size_t n : c.sizes) {
        const Bytes msg = synth(n, c.seed ^ n);
        const Bytes sig = dsa_sign(key, a, msg);
        if (!dsa_verify(key, a, msg, sig)) { cerr << "internal error: self-verification failed\n"; return 1; }
        const size_t ops = ops_for(c, n);
        cerr << "[" << an << "] " << n << " B (" << ops << " ops/sample)\n";
        cases.push_back(make_case(an, "internal", "sign", n, ops, measure([&] { sink(dsa_sign(key, a, msg.data(), msg.size())); }, ops, c.runs, c.warmup_sec)));
        bool all_ok = true;
        cases.push_back(make_case(an, "internal", "verify", n, ops, measure([&] { all_ok = dsa_verify(key, a, msg.data(), msg.size(), sig) && all_ok; }, ops, c.runs, c.warmup_sec)));
        if (!all_ok) { cerr << "internal error: verification failed during benchmark\n"; return 1; }
      }
    } else {
      sz["ciphertext_bytes"] = info(a).output;
      sz["shared_secret_bytes"] = kMlKemSharedSecretBytes;
      const EncapsResult e = kem_encapsulate(key, a);
      if (kem_decapsulate(key, a, e.ciphertext) != e.shared_secret) { cerr << "internal error: KEM self-test failed\n"; return 1; }
      cerr << "[" << an << "] encaps / decaps\n";
      cases.push_back(make_case(an, "none", "encaps", 0, c.block_ops, measure([&] { sink(kem_encapsulate(key, a).shared_secret); }, c.block_ops, c.runs, c.warmup_sec)));
      bool all_ok = true;
      cases.push_back(make_case(an, "none", "decaps", 0, c.block_ops, measure([&] { all_ok = (kem_decapsulate(key, a, e.ciphertext) == e.shared_secret) && all_ok; }, c.block_ops, c.runs, c.warmup_sec)));
      if (!all_ok) { cerr << "internal error: decapsulation mismatch during benchmark\n"; return 1; }
    }
    sizes[an] = sz;
    rss[an] = peak_rss_kib();
  }
  doc["cases"] = cases;
  doc["sizes"] = sizes;
  doc["peak_rss_kib_after_algo"] = rss;
  doc["peak_rss_kib_final"] = peak_rss_kib();
  write_doc(doc, c);
  return 0;
}

struct Cat {
  string name;
  function<void()> fn;
  vector<double> ns;
};

void run_categories(vector<Cat>& cats, const Cfg& c, const function<void()>& warm_fn) {
  const auto w0 = Clock::now();
  do { warm_fn(); } while (secs(Clock::now() - w0) < c.warmup_sec);
  mt19937_64 order(c.seed);  // schedule shuffling only (synthetic)
  vector<size_t> idx(cats.size());
  for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
  for (size_t it = 0; it < c.iters; ++it) {
    shuffle(idx.begin(), idx.end(), order);
    for (size_t i : idx) {
      const auto t0 = Clock::now();
      cats[i].fn();
      cats[i].ns.push_back(nanos(Clock::now() - t0));
    }
  }
}

// Bonus B: timing variance. ML-DSA verify (valid vs invalid inputs) or ML-KEM decaps (valid vs modified ciphertext / wrong key).
int cmd_timing(const Cfg& c) {
  require_pq_support();
  const Algo a = parse_algo(c.algo_one);
  const Bytes msg = synth(1024, c.seed);
  vector<Cat> cats;
  Json doc = Json::object();
  if (is_signature(a)) {
    const PKey key = generate_key(a), other = generate_key(a);
    const Bytes sig = dsa_sign(key, a, msg);
    Bytes f1 = sig, f2 = sig, zeros(sig.size(), 0), m2 = msg;
    f1.front() ^= 1; f2.back() ^= 1; m2[0] ^= 1;
    cats = {{"valid", [&] { g_sink = g_sink + dsa_verify(key, a, msg, sig); }, {}},
            {"sig_bitflip_first_byte", [&] { g_sink = g_sink + dsa_verify(key, a, msg, f1); }, {}},
            {"sig_bitflip_last_byte", [&] { g_sink = g_sink + dsa_verify(key, a, msg, f2); }, {}},
            {"message_modified", [&] { g_sink = g_sink + dsa_verify(key, a, m2, sig); }, {}},
            {"wrong_public_key", [&] { g_sink = g_sink + dsa_verify(other, a, msg, sig); }, {}},
            {"signature_all_zero", [&] { g_sink = g_sink + dsa_verify(key, a, msg, zeros); }, {}}};
    run_categories(cats, c, [&] { g_sink = g_sink + dsa_verify(key, a, msg, sig); });
  } else {
    const PKey key = generate_key(a), other = generate_key(a);
    const EncapsResult e = kem_encapsulate(key, a);
    Bytes f1 = e.ciphertext, f2 = e.ciphertext, rnd = synth(e.ciphertext.size(), c.seed + 1);
    f1.front() ^= 1; f2.back() ^= 1;
    cats = {{"valid_ciphertext", [&] { sink(kem_decapsulate(key, a, e.ciphertext)); }, {}},
            {"ct_bitflip_first_byte", [&] { sink(kem_decapsulate(key, a, f1)); }, {}},
            {"ct_bitflip_last_byte", [&] { sink(kem_decapsulate(key, a, f2)); }, {}},
            {"ct_random_bytes", [&] { sink(kem_decapsulate(key, a, rnd)); }, {}},
            {"wrong_private_key", [&] { sink(kem_decapsulate(other, a, e.ciphertext)); }, {}}};
    run_categories(cats, c, [&] { sink(kem_decapsulate(key, a, e.ciphertext)); });
  }
  doc["meta"] = build_meta(c);
  doc["algo"] = algo_name(a);
  doc["iterations"] = c.iters;
  Json cj = Json::object();
  for (const Cat& k : cats) cj[k.name] = Json(k.ns);
  doc["categories_ns"] = cj;
  write_doc(doc, c);
  return 0;
}

// Rejection-sampling study: single-call ML-DSA sign latencies.
int cmd_signdist(const Cfg& c) {
  require_pq_support();
  const Algo a = parse_algo(c.algo_one);
  if (!is_signature(a)) throw PqError(ExitCode::AlgoMismatch, "signdist needs an ML-DSA algorithm");
  const PKey key = generate_key(a);
  const Bytes msg = synth(1024, c.seed);
  SignOptions det;
  det.deterministic = true;
  vector<Bytes> many;
  many.reserve(256);
  for (size_t i = 0; i < 256; ++i) many.push_back(synth(64, c.seed + i));
  size_t k = 0;
  vector<Cat> cats = {{"hedged_same_message", [&] { sink(dsa_sign(key, a, msg)); }, {}},
                      {"deterministic_same_message", [&] { sink(dsa_sign(key, a, msg, det)); }, {}},
                      {"deterministic_varying_messages", [&] { sink(dsa_sign(key, a, many[k++ % many.size()], det)); }, {}}};
  run_categories(cats, c, [&] { sink(dsa_sign(key, a, msg)); });
  Json doc = Json::object();
  doc["meta"] = build_meta(c);
  doc["algo"] = algo_name(a);
  doc["iterations"] = c.iters;
  Json cj = Json::object();
  for (const Cat& x : cats) cj[x.name] = Json(x.ns);
  doc["categories_ns"] = cj;
  write_doc(doc, c);
  return 0;
}

const char* kUsage = R"(pqbench - Lab 6 benchmark engine (raw samples as JSON; plots generated by scripts/plot_bench.py)
  pqbench info
  pqbench run      [--algos mldsa-44,mldsa-65,mldsa-87,mlkem-512,mlkem-768,mlkem-1024] [--sizes 1024,16384,1048576,8388608]
                   [--runs 30] [--keygen-runs 30] [--warmup-sec 1.5] [--block-ops 1000] [--max-block-bytes 67108864]
                   [--seed 0x9e3779b97f4a7c15] [--out f.json]
  pqbench timing   [--algo mldsa-44|mlkem-512|...] [--iters 2000] [--warmup-sec 1] [--seed 0x9e3779b97f4a7c15] [--out f.json]
  pqbench signdist [--algo mldsa-44] [--iters 2000] [--warmup-sec 1.5] [--seed 0x9e3779b97f4a7c15] [--out f.json]
)";

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) { cerr << kUsage; return 2; }
    const string cmd = argv[1];
    if (cmd == "--help" || cmd == "-h" || cmd == "help") { cout << kUsage; return 0; }
    Cfg c;
    for (int i = 2; i < argc; ++i) {
      const string k = argv[i];
      if (k == "--help" || k == "-h") { cout << kUsage; return 0; }
      if (i + 1 >= argc) { cerr << "option " << k << " needs a value\n" << kUsage; return 2; }
      const string v = argv[++i];
      if (k == "--algos") { c.algos.clear(); for (auto& s : split(v)) c.algos.push_back(parse_algo(s)); }
      else if (k == "--sizes") { c.sizes.clear(); for (auto& s : split(v)) c.sizes.push_back(stoull(s)); }
      else if (k == "--runs") c.runs = stoi(v);
      else if (k == "--keygen-runs") c.keygen_runs = stoi(v);
      else if (k == "--warmup-sec") c.warmup_sec = stod(v);
      else if (k == "--block-ops") c.block_ops = stoull(v);
      else if (k == "--max-block-bytes") c.max_block_bytes = stoull(v);
      else if (k == "--seed") c.seed = stoull(v, nullptr, 0);
      else if (k == "--out") c.out = v;
      else if (k == "--algo") c.algo_one = v;
      else if (k == "--iters") c.iters = stoull(v);
      else { cerr << "unknown option " << k << "\n" << kUsage; return 2; }
    }
    if (c.runs < 1 || c.keygen_runs < 1 || c.block_ops < 1 || c.sizes.empty() || c.algos.empty()) {
      cerr << "invalid configuration\n";
      return 2;
    }
    if (cmd == "run") return cmd_run(c);
    if (cmd == "timing") return cmd_timing(c);
    if (cmd == "signdist") return cmd_signdist(c);
    if (cmd == "info") {
      Json m = build_meta(c);
      m["peak_rss_kib"] = peak_rss_kib();
      cout << m.dump(1) << "\n";
      return 0;
    }
    cerr << kUsage;
    return 2;
  } catch (const exception& e) {
    cerr << "pqbench: " << e.what() << "\n";
    return 1;
  }
}
