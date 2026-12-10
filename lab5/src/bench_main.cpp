// sigbench - raw-sample benchmark engine for Lab 5.
//
// Protocol: warm-up 1-2 s (including RSA keygen >= 1 pass), blocks of ~1,000 operations for
// small/medium sizes (bounded by max_block_bytes for 1 MiB / 8 MiB), N >= 30 independent timed
// blocks per case. Synthetic message data uses fixed-seed xorshift64 (0x9e3779b97f4a7c15);
// keys, ECDSA nonces, and RSA-PSS salts NEVER do.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "build_info.hpp"
#include "sig/common.hpp"
#include "sig/keys.hpp"
#include "sig/signer.hpp"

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

using nlohmann::json;
using namespace sig;
using Clock = std::chrono::steady_clock;

namespace {

volatile std::uint64_t g_sink = 0;  // defeats dead-code elimination
inline void sink(const Bytes& b) { g_sink = g_sink + b.size() + (b.empty() ? 0 : b[0]); }

struct Cfg {
  std::vector<Algo> algos = {Algo::EcdsaP256, Algo::EcdsaP384, Algo::RsaPss3072};
  std::vector<Hash> hashes = {Hash::Sha256};
  std::vector<std::size_t> sizes = {1024, 16384, 1048576, 8388608};
  int runs = 30;
  int keygen_runs = 30;
  double warmup_sec = 1.5;
  std::size_t block_ops = 1000;
  std::size_t max_block_bytes = 64u * 1024u * 1024u;  // bounds runtime for 1 MiB / 8 MiB messages
  int rsa_keygen_block = 1;                           // RSA-3072 keygen is heavy: 1 op per sample
  std::uint64_t seed = 0x9e3779b97f4a7c15ULL;         // fixed synthetic payload seed (cross-OS parity)
  std::string out;
  std::string algo_for_timing = "ecdsa-p256";
  std::size_t iters = 2000;
};

double secs(Clock::duration d) { return std::chrono::duration<double>(d).count(); }
double nanos(Clock::duration d) { return std::chrono::duration<double, std::nano>(d).count(); }

std::string now_iso() {
  std::time_t t = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

std::string hex_u64(std::uint64_t v) {
  std::ostringstream oss;
  oss << "0x" << std::hex << v;
  return oss.str();
}

std::string trim_str(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
  std::size_t i = 0;
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
  return s.substr(i);
}

#if defined(_WIN32)
std::string detect_cpu_model() {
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

std::string detect_power_plan() {
  FILE* fp = _popen("powercfg /getactivescheme", "r");
  if (!fp) return "unknown";
  char buf[512] = {};
  std::string line;
  if (fgets(buf, sizeof(buf), fp)) line = trim_str(buf);
  _pclose(fp);
  return line.empty() ? "unknown" : line;
}

std::string detect_os_version() {
  HKEY hk = nullptr;
  char prod[128] = {}, build[64] = {};
  DWORD ps = sizeof(prod), bs = sizeof(build);
  if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
    RegQueryValueExA(hk, "ProductName", nullptr, nullptr, reinterpret_cast<LPBYTE>(prod), &ps);
    RegQueryValueExA(hk, "CurrentBuild", nullptr, nullptr, reinterpret_cast<LPBYTE>(build), &bs);
    RegCloseKey(hk);
    if (prod[0] != '\0') return std::string(prod) + (build[0] != '\0' ? std::string(" (Build ") + build + ")" : "");
  }
  return "Windows";
}

std::string detect_storage_type() {
  FILE* fp = _popen("powershell -NoProfile -Command \"(Get-PhysicalDisk | Select-Object -First 1 -ExpandProperty MediaType)\"", "r");
  if (!fp) return "unknown";
  char buf[128] = {};
  std::string out;
  if (fgets(buf, sizeof(buf), fp)) out = trim_str(buf);
  _pclose(fp);
  return out.empty() ? "unknown" : out;
}
#elif defined(__linux__)
std::string read_first_match(const char* path, const char* prefix) {
  std::ifstream f(path);
  std::string line;
  while (std::getline(f, line)) {
    if (line.rfind(prefix, 0) == 0) {
      auto colon = line.find(':');
      if (colon != std::string::npos) return trim_str(line.substr(colon + 1));
    }
  }
  return "";
}

std::string detect_cpu_model() {
  std::string m = read_first_match("/proc/cpuinfo", "model name");
  return m.empty() ? "unknown" : m;
}

double detect_ram_gib() {
  std::string v = read_first_match("/proc/meminfo", "MemTotal");
  if (v.empty()) return 0.0;
  try {
    const double kib = std::stod(v);
    return kib / (1024.0 * 1024.0);
  } catch (...) {
    return 0.0;
  }
}

std::string detect_power_plan() {
  std::ifstream f("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");
  std::string line;
  if (std::getline(f, line)) return trim_str(line);
  return "unknown";
}

std::string detect_os_version() {
  std::ifstream f("/etc/os-release");
  std::string line;
  while (std::getline(f, line)) {
    if (line.rfind("PRETTY_NAME=", 0) == 0) {
      std::string v = line.substr(12);
      if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
      return v;
    }
  }
  struct utsname u{};
  if (uname(&u) == 0) return std::string(u.sysname) + " " + u.release;
  return "Linux";
}

std::string detect_storage_type() {
  FILE* fp = popen("lsblk -d -o NAME,ROTA,TYPE -n 2>/dev/null | head -n 3", "r");
  if (!fp) return "unknown";
  char buf[256] = {};
  std::string acc;
  while (fgets(buf, sizeof(buf), fp)) {
    if (!acc.empty()) acc += "; ";
    acc += trim_str(buf);
  }
  pclose(fp);
  return acc.empty() ? "unknown" : acc;
}
#else
std::string detect_cpu_model() { return "unknown"; }
double detect_ram_gib() { return 0.0; }
std::string detect_power_plan() { return "unknown"; }
std::string detect_os_version() { return "unknown"; }
std::string detect_storage_type() { return "unknown"; }
#endif

std::uint64_t peak_rss_kib() {
#if defined(_WIN32)
  PROCESS_MEMORY_COUNTERS pmc{};
  if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) return static_cast<std::uint64_t>(pmc.PeakWorkingSetSize / 1024);
  return 0;
#else
  struct rusage ru{};
  getrusage(RUSAGE_SELF, &ru);
#  if defined(__APPLE__)
  return static_cast<std::uint64_t>(ru.ru_maxrss / 1024);
#  else
  return static_cast<std::uint64_t>(ru.ru_maxrss);
#  endif
#endif
}

// Identical fixed-seed xorshift64 across Windows and Linux (NEVER for keys/nonces/salts).
Bytes synth(std::size_t n, std::uint64_t seed) {
  std::uint64_t x = seed ? seed : 0x9e3779b97f4a7c15ULL;
  Bytes b(n);
  for (std::size_t i = 0; i < n; i += 8) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    for (std::size_t j = 0; j < 8 && i + j < n; ++j) b[i + j] = static_cast<std::uint8_t>(x >> (8 * j));
  }
  return b;
}

// Warm-up for `warm` seconds (at least 1 call), then `runs` timed blocks of `ops` calls each.
template <class F>
std::vector<double> measure(F&& op, std::size_t ops, int runs, double warm) {
  const auto w0 = Clock::now();
  do { op(); } while (secs(Clock::now() - w0) < warm);
  std::vector<double> samples;
  samples.reserve(static_cast<std::size_t>(runs));
  for (int r = 0; r < runs; ++r) {
    const auto t0 = Clock::now();
    for (std::size_t i = 0; i < ops; ++i) op();
    samples.push_back(nanos(Clock::now() - t0) / static_cast<double>(ops));
  }
  return samples;
}

std::size_t ops_for(const Cfg& c, std::size_t msg_bytes) {
  return std::max<std::size_t>(1, std::min<std::size_t>(c.block_ops, c.max_block_bytes / std::max<std::size_t>(1, msg_bytes)));
}

json make_case(const std::string& algo, const std::string& hash, const std::string& op, std::size_t bytes, std::size_t ops,
               const std::vector<double>& samples) {
  return json{{"algo", algo}, {"hash", hash}, {"op", op}, {"msg_bytes", bytes}, {"ops_per_block", ops},
              {"runs", samples.size()}, {"samples_ns", samples}};
}

std::vector<std::string> split(const std::string& s, char sep = ',') {
  std::vector<std::string> out;
  std::stringstream ss(s);
  std::string tok;
  while (std::getline(ss, tok, sep))
    if (!tok.empty()) out.push_back(tok);
  return out;
}

json build_meta(const Cfg& c) {
#if defined(_WIN32)
  const char* os = "Windows";
#elif defined(__APPLE__)
  const char* os = "macOS";
#else
  const char* os = "Linux";
#endif
  return json{{"schema", "sigbench-v2"},
              {"timestamp_utc", now_iso()},
              {"os", os},
              {"os_version", detect_os_version()},
              {"cpu_model", detect_cpu_model()},
              {"logical_cpus", std::thread::hardware_concurrency()},
              {"ram_gib", detect_ram_gib()},
              {"storage_type", detect_storage_type()},
              {"power_plan_or_governor", detect_power_plan()},
              {"compiler", std::string(build::kCompilerId) + " " + build::kCompilerVersion},
              {"build_type", build::kBuildType},
              {"cxx_flags", build::kCxxFlags},
              {"openssl", openssl_version_string()},
              {"cryptopp", cryptopp_version_string()},
              {"config",
               {{"runs", c.runs},
                {"keygen_runs", c.keygen_runs},
                {"warmup_sec", c.warmup_sec},
                {"block_ops", c.block_ops},
                {"max_block_bytes", c.max_block_bytes},
                {"seed_synthetic_data_only", hex_u64(c.seed)}}}};
}

int cmd_run(const Cfg& c) {
  json doc;
  doc["meta"] = build_meta(c);
  json cases = json::array(), sizes = json::object(), rss = json::object();

  // Hash-only baseline (SHA-2 through OpenSSL): quantifies hash-cost dominance vs message size.
  std::vector<Hash> all_hashes = c.hashes;
  if (std::find(all_hashes.begin(), all_hashes.end(), Hash::Sha256) == all_hashes.end()) all_hashes.push_back(Hash::Sha256);
  for (Hash h : all_hashes)
    for (std::size_t n : c.sizes) {
      const Bytes msg = synth(n, c.seed ^ n);
      const std::size_t ops = ops_for(c, n);
      std::cerr << "[hash " << hash_name(h) << "] " << n << " B (" << ops << " ops/sample)\n";
      cases.push_back(make_case("none", hash_name(h), "hash", n, ops, measure([&] { sink(digest(h, msg)); }, ops, c.runs, c.warmup_sec)));
    }

  for (Algo a : c.algos) {
    const std::string an = algo_name(a);
    {
      const std::size_t ops = is_ecdsa(a) ? c.block_ops : static_cast<std::size_t>(c.rsa_keygen_block);
      // Warm up all keygen benchmarks (>= 1 pass / <= 1.0 s for heavy RSA-3072 keygen).
      const double warm = is_ecdsa(a) ? c.warmup_sec : std::min(c.warmup_sec, 1.0);
      std::cerr << "[" << an << "] keygen (" << ops << " ops/sample, warmup=" << warm << "s)\n";
      cases.push_back(make_case(an, "none", "keygen", 0, ops,
                                measure([&] { PKey k = generate_key(a); g_sink = g_sink + 1; }, ops, c.keygen_runs, warm)));
    }
    const PKey key = generate_key(a);
    const Bytes raw_probe = make_signer(key, a, Hash::Sha256)->sign(Bytes{'p'});
    json sz = {{"raw_signature_bytes", raw_probe.size()},
               {"public_key_spki_der_bytes", encode_public_key(key, KeyFormat::Der).size()},
               {"private_key_pkcs8_der_bytes", encode_private_key(key, KeyFormat::Der).size()},
               {"public_key_pem_bytes", encode_public_key(key, KeyFormat::Pem).size()}};
    if (is_ecdsa(a)) sz["der_signature_bytes_typical"] = ecdsa_p1363_to_der(a, raw_probe).size();
    sizes[an] = sz;

    for (Hash h : c.hashes) {
      try { check_hash_policy(a, h); } catch (const SigError&) { continue; }
      const auto signer = make_signer(key, a, h);
      const auto verifier = make_verifier(key, a, h);
      for (std::size_t n : c.sizes) {
        const Bytes msg = synth(n, c.seed ^ n);
        const Bytes sig = signer->sign(msg);
        if (!verifier->verify(msg, sig)) { std::cerr << "internal error: self-verification failed\n"; return 1; }
        const std::size_t ops = ops_for(c, n);
        std::cerr << "[" << an << "/" << hash_name(h) << "] " << n << " B (" << ops << " ops/sample)\n";
        cases.push_back(make_case(an, hash_name(h), "sign", n, ops,
                                  measure([&] { sink(signer->sign(msg.data(), msg.size())); }, ops, c.runs, c.warmup_sec)));
        bool all_ok = true;
        cases.push_back(make_case(an, hash_name(h), "verify", n, ops,
                                  measure([&] { all_ok = verifier->verify(msg.data(), msg.size(), sig) && all_ok; }, ops, c.runs, c.warmup_sec)));
        if (!all_ok) { std::cerr << "internal error: verification failed during benchmark\n"; return 1; }
      }
    }
    rss[an] = peak_rss_kib();
  }
  doc["cases"] = cases;
  doc["sizes"] = sizes;
  doc["peak_rss_kib_after_algo"] = rss;
  doc["peak_rss_kib_final"] = peak_rss_kib();
  const std::string text = doc.dump(1);
  if (c.out.empty()) std::cout << text << "\n";
  else std::ofstream(c.out, std::ios::binary) << text << "\n";
  return 0;
}

int cmd_timing(const Cfg& c) {
  const Algo a = parse_algo(c.algo_for_timing);
  const Hash h = c.hashes.front();
  check_hash_policy(a, h);
  const PKey key = generate_key(a), other = generate_key(a);
  const auto signer = make_signer(key, a, h);
  const auto verifier = make_verifier(key, a, h);
  const auto verifier_wrong_key = make_verifier(other, a, h);
  const Bytes msg = synth(1024, c.seed);
  const Bytes sig = signer->sign(msg);
  Bytes flip_first = sig, flip_last = sig, zeros(sig.size(), 0);
  flip_first.front() ^= 0x01;
  flip_last.back() ^= 0x01;
  Bytes msg2 = msg;
  msg2[0] ^= 0x01;

  struct Cat { std::string name; std::function<bool()> fn; std::vector<double> ns; };
  std::vector<Cat> cats = {
      {"valid", [&] { return verifier->verify(msg, sig); }, {}},
      {"sig_bitflip_first_byte", [&] { return verifier->verify(msg, flip_first); }, {}},
      {"sig_bitflip_last_byte", [&] { return verifier->verify(msg, flip_last); }, {}},
      {"message_modified", [&] { return verifier->verify(msg2, sig); }, {}},
      {"wrong_public_key", [&] { return verifier_wrong_key->verify(msg, sig); }, {}},
      {"signature_all_zero", [&] { return verifier->verify(msg, zeros); }, {}}};

  const auto w0 = Clock::now();
  do { g_sink = g_sink + (verifier->verify(msg, sig) ? 1 : 0); } while (secs(Clock::now() - w0) < c.warmup_sec);

  std::mt19937_64 order_rng(c.seed);  // schedule shuffling only (not cryptographic)
  std::vector<std::size_t> idx(cats.size());
  for (std::size_t i = 0; i < idx.size(); ++i) idx[i] = i;
  for (std::size_t it = 0; it < c.iters; ++it) {
    std::shuffle(idx.begin(), idx.end(), order_rng);
    for (std::size_t i : idx) {
      const auto t0 = Clock::now();
      const bool r = cats[i].fn();
      const auto t1 = Clock::now();
      g_sink = g_sink + (r ? 1 : 0);
      cats[i].ns.push_back(nanos(t1 - t0));
    }
  }
  json doc;
  doc["meta"] = build_meta(c);
  doc["algo"] = algo_name(a);
  doc["hash"] = hash_name(h);
  doc["iterations"] = c.iters;
  json cj = json::object();
  for (const Cat& k : cats) cj[k.name] = k.ns;
  doc["categories_ns"] = cj;
  const std::string text = doc.dump(1);
  if (c.out.empty()) std::cout << text << "\n";
  else std::ofstream(c.out, std::ios::binary) << text << "\n";
  return 0;
}

int cmd_info(const Cfg& c) {
  json m = build_meta(c);
  m["peak_rss_kib"] = peak_rss_kib();
  std::cout << m.dump(1) << "\n";
  return 0;
}

const char* kUsage = R"(sigbench - Lab 5 benchmark engine (raw samples as JSON; plots/summary via scripts/plot_bench.py or notebook)
  sigbench info
  sigbench run    [--algos ecdsa-p256,ecdsa-p384,rsa-pss-3072] [--hashes sha256[,sha384]]
                  [--sizes 1024,16384,1048576,8388608] [--runs 30] [--keygen-runs 30]
                  [--warmup-sec 1.5] [--block-ops 1000] [--max-block-bytes 67108864]
                  [--seed 0x9e3779b97f4a7c15] [--out results.json]
  sigbench timing [--algo ecdsa-p256] [--hashes sha256] [--iters 2000] [--warmup-sec 1] [--out timing.json]
)";

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) { std::cerr << kUsage; return 2; }
    const std::string cmd = argv[1];
    if (cmd == "--help" || cmd == "-h" || cmd == "help") { std::cout << kUsage; return 0; }
    Cfg c;
    for (int i = 2; i < argc; ++i) {
      const std::string k = argv[i];
      if (k == "--help" || k == "-h") { std::cout << kUsage; return 0; }
      if (i + 1 >= argc) { std::cerr << "option " << k << " needs a value\n" << kUsage; return 2; }
      const std::string v = argv[++i];
      if (k == "--algos") { c.algos.clear(); for (auto& s : split(v)) c.algos.push_back(parse_algo(s)); }
      else if (k == "--hashes") { c.hashes.clear(); for (auto& s : split(v)) c.hashes.push_back(parse_hash(s)); }
      else if (k == "--sizes") { c.sizes.clear(); for (auto& s : split(v)) c.sizes.push_back(std::stoull(s)); }
      else if (k == "--runs") c.runs = std::stoi(v);
      else if (k == "--keygen-runs") c.keygen_runs = std::stoi(v);
      else if (k == "--warmup-sec") c.warmup_sec = std::stod(v);
      else if (k == "--block-ops") c.block_ops = std::stoull(v);
      else if (k == "--max-block-bytes") c.max_block_bytes = std::stoull(v);
      else if (k == "--seed") c.seed = std::stoull(v, nullptr, 0);
      else if (k == "--out") c.out = v;
      else if (k == "--algo") c.algo_for_timing = v;
      else if (k == "--iters") c.iters = std::stoull(v);
      else { std::cerr << "unknown option " << k << "\n" << kUsage; return 2; }
    }
    if (c.runs < 1 || c.keygen_runs < 1 || c.block_ops < 1 || c.sizes.empty() || c.algos.empty() || c.hashes.empty()) {
      std::cerr << "invalid configuration\n";
      return 2;
    }
    if (cmd == "run") return cmd_run(c);
    if (cmd == "timing") return cmd_timing(c);
    if (cmd == "info") return cmd_info(c);
    std::cerr << kUsage;
    return 2;
  } catch (const std::exception& e) {
    std::cerr << "sigbench: " << e.what() << "\n";
    return 1;
  }
}
