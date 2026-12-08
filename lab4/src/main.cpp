// hashtool - Lab 4: hashing suite (SHA-2 / SHA-3 / SHAKE), X.509 verifier, KAT runner, benchmark.
// Fail-closed CLI: unknown options, unsupported algorithms or malformed input => non-zero exit.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <filesystem>
#include <cctype>
#include <vector>

#include "hash_engine.hpp"
#include "kat_runner.hpp"
#include "util.hpp"
#include "x509_parser.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <shellapi.h>
#ifdef _MSC_VER
#pragma comment(lib, "shell32.lib")
#endif
#endif

using namespace lab4;

namespace {

const char* kVersion = "hashtool 1.0 (Lab 4)";

void print_usage(std::ostream& o) {
  o << R"(Usage:
  hashtool hash --algo <alg> (--in FILE | --text "...") [--outlen N] [--out FILE]
                [--encode hex|base64|raw] [--stream | --mmap | --io stream|mmap] [--verbose]
  hashtool cert-verify --cert FILE [--issuer FILE] [--out report.json]
                [--allow-legacy] [--ignore-validity]
  hashtool gen-data --size <bytes> --out FILE [--seed 0x9e3779b97f4a7c15]
  hashtool bench --algo <alg> --in FILE [--io stream|mmap] [--runs 30] [--warmup-sec 2]
                [--ops-per-block N] [--size-label 1MB] [--os-label ubuntu]
                [--data-seed 0x9e3779b97f4a7c15] [--csv FILE] [--outlen N]
  hashtool --kat vectors.json [--verbose]
  hashtool --list-algos | --version | --help

Algorithms: sha224 sha256 sha384 sha512 sha3-224 sha3-256 sha3-384 sha3-512 shake128 shake256
(SHAKE requires --outlen <bytes>.  md5/sha1 need --allow-legacy and exist for attack demos only.)
(gen-data generates repeatable synthetic benchmark payloads ONLY — never for keys/IVs/nonces.)
(bench default ops-per-block: adaptive ~128 MiB/block, clamped to [1, 1000] ops/block.)

Exit codes: 0 ok | 1 usage/unsupported parameter | 2 I/O error | 3 verification failed | 4 crypto/KAT failure
)";
}

struct Args {
  std::string cmd;
  std::map<std::string, std::string> kv;
  std::set<std::string> flags;
  bool has(const std::string& k) const { return kv.count(k) || flags.count(k); }
  std::string get(const std::string& k, const std::string& def = "") const {
    auto it = kv.find(k);
    return it == kv.end() ? def : it->second;
  }
};

Args parse_args(const std::vector<std::string>& a, size_t start, const std::set<std::string>& value_opts,
                const std::set<std::string>& flag_opts) {
  Args r;
  for (size_t i = start; i < a.size(); ++i) {
    const std::string& t = a[i];
    if (t.rfind("--", 0) != 0) throw Error(EXIT_USAGE, "unexpected argument: " + t);
    std::string k = t.substr(2);
    if (r.has(k)) throw Error(EXIT_USAGE, "duplicate option --" + k);
    if (flag_opts.count(k)) { r.flags.insert(k); continue; }
    if (!value_opts.count(k)) throw Error(EXIT_USAGE, "unknown option --" + k);
    if (i + 1 >= a.size()) throw Error(EXIT_USAGE, "option --" + k + " requires a value");
    r.kv[k] = a[++i];
  }
  return r;
}

uint64_t parse_uint(const std::string& s, const char* what, uint64_t max) {
  if (s.empty() || s.size() > 19 || !std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c); }))
    throw Error(EXIT_USAGE, std::string(what) + " must be a non-negative integer");
  uint64_t v = std::stoull(s);
  if (v > max) throw Error(EXIT_USAGE, std::string(what) + " is out of range");
  return v;
}

double parse_double(const std::string& s, const char* what) {
  try {
    size_t pos = 0;
    double v = std::stod(s, &pos);
    if (pos != s.size() || v < 0 || v > 3600) throw std::invalid_argument("x");
    return v;
  } catch (...) { throw Error(EXIT_USAGE, std::string(what) + " must be a number in [0,3600]"); }
}

uint64_t parse_seed_u64(const std::string& s, const char* what) {
  if (s.empty()) throw Error(EXIT_USAGE, std::string(what) + " must not be empty");
  int base = 10;
  std::string digits = s;
  if (s.rfind("0x", 0) == 0 || s.rfind("0X", 0) == 0) {
    base = 16;
    digits = s.substr(2);
    if (digits.empty() || digits.size() > 16 ||
        !std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isxdigit(c) != 0; }))
      throw Error(EXIT_USAGE, std::string(what) + " has invalid hexadecimal digits");
  } else {
    if (digits.size() > 20 ||
        !std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isdigit(c) != 0; }))
      throw Error(EXIT_USAGE, std::string(what) + " must be a positive integer or 0x-hex");
  }
  try {
    size_t pos = 0;
    uint64_t v = std::stoull(digits, &pos, base);
    if (pos != digits.size() || v == 0)
      throw Error(EXIT_USAGE, std::string(what) + " must be a non-zero 64-bit unsigned integer");
    return v;
  } catch (const Error&) {
    throw;
  } catch (...) {
    throw Error(EXIT_USAGE, std::string(what) + " is out of uint64 range");
  }
}

std::string format_seed_hex(uint64_t seed) {
  std::ostringstream oss;
  oss << "0x" << std::hex << std::nouppercase << std::setw(16) << std::setfill('0') << seed;
  return oss.str();
}

double t_critical_95(size_t df) {
  static constexpr double kTable[30] = {
      12.706, 4.303, 3.182, 2.776, 2.571, 2.447, 2.365, 2.306, 2.262, 2.228,
      2.201,  2.179, 2.160, 2.145, 2.131, 2.120, 2.110, 2.101, 2.093, 2.086,
      2.080,  2.074, 2.069, 2.064, 2.060, 2.056, 2.052, 2.048, 2.045, 2.042};
  if (df == 0) return 0.0;
  if (df <= 30) return kTable[df - 1];
  if (df < 40) return 2.042;
  if (df < 60) return 2.021;
  if (df < 120) return 2.000;
  return 1.980;
}

struct BenchStats {
  size_t n = 0;
  double mean = 0.0;
  double median = 0.0;
  double stddev = 0.0;
  double ci_lo = 0.0;
  double ci_hi = 0.0;
};

BenchStats compute_bench_stats(std::vector<double> v) {
  BenchStats s;
  s.n = v.size();
  if (v.empty()) return s;
  std::sort(v.begin(), v.end());
  s.median = (v.size() % 2 != 0) ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
  double sum = 0.0;
  for (double x : v) sum += x;
  s.mean = sum / static_cast<double>(v.size());
  if (v.size() > 1) {
    double acc = 0.0;
    for (double x : v) acc += (x - s.mean) * (x - s.mean);
    s.stddev = std::sqrt(acc / static_cast<double>(v.size() - 1));
    const double half = t_critical_95(v.size() - 1) * s.stddev / std::sqrt(static_cast<double>(v.size()));
    s.ci_lo = s.mean - half;
    s.ci_hi = s.mean + half;
  } else {
    s.ci_lo = s.mean;
    s.ci_hi = s.mean;
  }
  return s;
}

volatile uint8_t g_bench_sink = 0;  // prevents optimizer from discarding digest work

void write_stdout_raw(const Bytes& b) {
#ifdef _WIN32
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  if (!b.empty() && std::fwrite(b.data(), 1, b.size(), stdout) != b.size()) throw Error(EXIT_IO, "stdout write error");
  std::fflush(stdout);
}

IoMode pick_io_mode(const Args& a) {
  int n = (int)a.flags.count("stream") + (int)a.flags.count("mmap") + (int)a.kv.count("io");
  if (n > 1) throw Error(EXIT_USAGE, "specify only one of --stream, --mmap, --io");
  if (a.flags.count("mmap")) return IoMode::Mmap;
  if (a.kv.count("io")) return parse_io_mode(a.get("io"));
  return IoMode::Stream;  // default: fixed-memory streaming
}

// ------------------------------------------------------------------ hash
int cmd_hash(const Args& a) {
  if (!a.kv.count("algo")) throw Error(EXIT_USAGE, "--algo is required");
  const std::string algo_name = a.get("algo");
  const AlgoInfo& algo = lookup_algo(algo_name, a.flags.count("allow-legacy") > 0);
  size_t outlen = a.kv.count("outlen") ? (size_t)parse_uint(a.get("outlen"), "--outlen", kMaxXofLen) : 0;
  if (a.kv.count("outlen") && outlen == 0) throw Error(EXIT_USAGE, "--outlen must be >= 1");
  resolve_outlen(algo, outlen);  // validate early (before touching any file)

  if (a.kv.count("in") == a.kv.count("text"))
    throw Error(EXIT_USAGE, "exactly one of --in FILE or --text STRING is required");
  std::string enc = a.get("encode", "hex");
  if (enc != "hex" && enc != "base64" && enc != "raw") throw Error(EXIT_USAGE, "--encode must be hex|base64|raw");
  IoMode mode = pick_io_mode(a);
  if (a.kv.count("text") && mode == IoMode::Mmap) throw Error(EXIT_USAGE, "--mmap requires --in FILE");

  if (algo.legacy) std::cerr << "WARNING: " << algo.name << " is broken; use only for attack demonstrations.\n";

  auto t0 = std::chrono::steady_clock::now();
  HashResult r;
  std::string label;
  if (a.kv.count("in")) {
    label = a.get("in");
    r = hash_file(algo, label, outlen, mode);
  } else {
    label = "-";
    const std::string& s = a.kv.at("text");  // UTF-8 bytes exactly as given
    r.digest = hash_bytes(algo, s, outlen);
    r.bytes_processed = s.size();
  }
  double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

  if (a.kv.count("out")) {
    bool explicit_enc = a.kv.count("encode") > 0;
    if (explicit_enc && enc != "raw") {
      std::string txt = encode_bytes(r.digest, enc) + "\n";
      write_text_file(a.get("out"), txt);
    } else {
      write_file(a.get("out"), r.digest);  // default for files: raw binary
    }
    if (!explicit_enc || enc != "raw") std::cout << encode_bytes(r.digest, enc == "raw" ? "hex" : enc) << "  " << label << "\n";
  } else if (enc == "raw") {
    write_stdout_raw(r.digest);
  } else {
    std::cout << encode_bytes(r.digest, enc) << "  " << label << "\n";
  }
  if (a.flags.count("verbose")) {
    double mib = (double)r.bytes_processed / 1048576.0;
    std::cerr << "[verbose] algo=" << algo.name << " io=" << (mode == IoMode::Mmap ? "mmap" : "stream")
              << " bytes=" << r.bytes_processed << " time=" << secs * 1000 << "ms"
              << " throughput=" << (secs > 0 ? mib / secs : 0.0) << " MiB/s\n";
  }
  return EXIT_OK;
}

// ------------------------------------------------------------------ gen-data
int cmd_gen_data(const Args& a) {
  if (!a.kv.count("size") || !a.kv.count("out"))
    throw Error(EXIT_USAGE, "gen-data requires --size and --out");
  uint64_t size = parse_uint(a.get("size"), "--size", kMaxSyntheticFileBytes);
  uint64_t seed = a.kv.count("seed") ? parse_seed_u64(a.get("seed"), "--seed") : kDefaultBenchSeed;
  std::string out = a.get("out");
  generate_synthetic_file(out, size, seed);
  std::cout << "generated " << out << " (" << size << " bytes, seed=" << format_seed_hex(seed) << ")\n";
  return EXIT_OK;
}

// ------------------------------------------------------------------ bench
int cmd_bench(const Args& a) {
  if (!a.kv.count("algo") || !a.kv.count("in")) throw Error(EXIT_USAGE, "bench requires --algo and --in");
  const std::string algo_name = a.get("algo");
  const AlgoInfo& algo = lookup_algo(algo_name);
  size_t outlen = a.kv.count("outlen") ? (size_t)parse_uint(a.get("outlen"), "--outlen", kMaxXofLen) : 0;
  resolve_outlen(algo, outlen);
  IoMode mode = parse_io_mode(a.get("io", "stream"));
  int runs = (int)parse_uint(a.get("runs", "30"), "--runs", 10000);
  double warm = parse_double(a.get("warmup-sec", "2"), "--warmup-sec");
  if (runs < 1) throw Error(EXIT_USAGE, "--runs must be >= 1");
  std::string path = a.get("in");
  std::string os_label = a.get("os-label", "unknown"), size_label = a.get("size-label", "custom");
  std::string io_label = mode == IoMode::Mmap ? "mmap" : "stream";
  std::string data_seed = a.get("data-seed", "external");

  // Warm-up: stabilise page cache, allocator, CPU frequency (>= 1 pass).
  auto w0 = std::chrono::steady_clock::now();
  uint64_t size = 0;
  do {
    HashResult wr = hash_file(algo, path, outlen, mode);
    size = wr.bytes_processed;
    if (!wr.digest.empty()) g_bench_sink = static_cast<uint8_t>(g_bench_sink ^ wr.digest[0]);
  } while (std::chrono::duration<double>(std::chrono::steady_clock::now() - w0).count() < warm);

  uint32_t ops_per_block = a.kv.count("ops-per-block")
                               ? static_cast<uint32_t>(parse_uint(a.get("ops-per-block"), "--ops-per-block", 100000))
                               : recommended_ops_per_block(size);
  if (ops_per_block < 1) throw Error(EXIT_USAGE, "--ops-per-block must be >= 1");
  const uint64_t block_bytes = size * static_cast<uint64_t>(ops_per_block);

  std::ostringstream rows;
  const char* header =
      "os,algorithm,io_mode,size_label,size_bytes,ops_per_block,block_bytes,run_id,"
      "block_elapsed_ms,elapsed_ms,throughput_mbps,cpu_ms,warmup_sec,data_seed\n";
  std::vector<double> mbps_samples;
  std::vector<double> op_ms_samples;
  mbps_samples.reserve(static_cast<size_t>(runs));
  op_ms_samples.reserve(static_cast<size_t>(runs));

  for (int i = 1; i <= runs; ++i) {
    double c0 = process_cpu_seconds();
    auto t0 = std::chrono::steady_clock::now();
    uint64_t processed_in_block = 0;
    for (uint32_t op = 0; op < ops_per_block; ++op) {
      HashResult r = hash_file(algo, path, outlen, mode);
      processed_in_block += r.bytes_processed;
      if (!r.digest.empty()) g_bench_sink = static_cast<uint8_t>(g_bench_sink ^ r.digest[0]);
    }
    double block_el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    double block_cpu = process_cpu_seconds() - c0;
    double block_el_ms = block_el * 1000.0;
    double op_el_ms = block_el_ms / static_cast<double>(ops_per_block);
    double op_cpu_ms = (block_cpu * 1000.0) / static_cast<double>(ops_per_block);
    double mbps = block_el > 0.0 ? (static_cast<double>(processed_in_block) / 1048576.0) / block_el : 0.0;

    mbps_samples.push_back(mbps);
    op_ms_samples.push_back(op_el_ms);

    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "%s,%s,%s,%s,%llu,%u,%llu,%d,%.4f,%.4f,%.2f,%.4f,%.2f,%s\n",
                  os_label.c_str(), algo.name.c_str(), io_label.c_str(), size_label.c_str(),
                  (unsigned long long)size, ops_per_block, (unsigned long long)processed_in_block, i,
                  block_el_ms, op_el_ms, mbps, op_cpu_ms, warm, data_seed.c_str());
    rows << buf;
  }

  BenchStats tp = compute_bench_stats(mbps_samples);
  BenchStats lat = compute_bench_stats(op_ms_samples);
  std::ostringstream summary;
  summary << std::fixed << std::setprecision(2)
          << "[bench] os=" << os_label << " algo=" << algo.name << " io=" << io_label
          << " size=" << size_label << " (" << size << " B) ops/block=" << ops_per_block
          << " block=" << block_bytes << " B runs=" << runs << " warmup=" << warm << "s seed=" << data_seed
          << " | throughput=" << tp.mean << " MiB/s (median=" << tp.median << ", std=" << tp.stddev
          << ", 95%CI=[" << tp.ci_lo << ", " << tp.ci_hi << "])"
          << std::setprecision(4)
          << " | latency=" << lat.mean << " ms/op (median=" << lat.median << ", std=" << lat.stddev
          << ", 95%CI=[" << lat.ci_lo << ", " << lat.ci_hi << "])\n";

  if (a.kv.count("csv")) {
    std::string p = a.get("csv");
    bool fresh = !std::filesystem::exists(u8path_of(p)) || std::filesystem::file_size(u8path_of(p)) == 0;
    std::ofstream f(u8path_of(p), std::ios::app | std::ios::binary);
    if (!f) throw Error(EXIT_IO, "cannot open CSV output: " + p);
    if (fresh) f << header;
    f << rows.str();
    if (!f) throw Error(EXIT_IO, "CSV write error");
    std::cout << summary.str();
  } else {
    std::cerr << summary.str();
    std::cout << header << rows.str();
  }
  return EXIT_OK;
}

// ------------------------------------------------------------------ cert-verify
int cmd_cert(const Args& a) {
  if (!a.kv.count("cert")) throw Error(EXIT_USAGE, "--cert is required");
  CertOptions opt;
  opt.allow_legacy = a.flags.count("allow-legacy") > 0;
  opt.ignore_validity = a.flags.count("ignore-validity") > 0;
  CertReport rep = analyze_certificate_files(a.get("cert"), a.get("issuer"), opt);
  std::string text = rep.json.dump(2);
  std::cout << text << "\n";
  if (a.kv.count("out")) write_text_file(a.get("out"), text + "\n");
  if (!rep.ok) {
    std::cerr << "RESULT: " << rep.status << " -> certificate NOT trusted (fail closed)\n";
    return EXIT_VERIFY;
  }
  std::cerr << "RESULT: " << rep.status << "\n";
  return EXIT_OK;
}

int dispatch(const std::vector<std::string>& v) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
#endif
  if (v.size() < 2) { print_usage(std::cerr); return EXIT_USAGE; }
  const std::string& first = v[1];
  if (first == "--help" || first == "-h") { print_usage(std::cout); return EXIT_OK; }
  if (first == "--version") { std::cout << kVersion << "\n"; return EXIT_OK; }
  if (first == "--list-algos") {
    for (auto& s : supported_algos()) std::cout << s << "\n";
    return EXIT_OK;
  }
  if (first == "--kat") {
    Args a = parse_args(v, 1, {"kat"}, {"verbose"});
    KatSummary s = run_kat_file(a.get("kat"), std::cout, a.flags.count("verbose") > 0);
    return s.all_passed() ? EXIT_OK : EXIT_CRYPTO;
  }
  if (first == "hash")
    return cmd_hash(parse_args(v, 2, {"algo", "in", "text", "out", "outlen", "encode", "io"},
                               {"stream", "mmap", "verbose", "allow-legacy"}));
  if (first == "gen-data")
    return cmd_gen_data(parse_args(v, 2, {"size", "out", "seed"}, {}));
  if (first == "bench")
    return cmd_bench(parse_args(v, 2,
                                {"algo", "in", "io", "runs", "warmup-sec", "ops-per-block",
                                 "size-label", "os-label", "csv", "outlen", "data-seed"},
                                {}));
  if (first == "cert-verify")
    return cmd_cert(parse_args(v, 2, {"cert", "issuer", "out"}, {"allow-legacy", "ignore-validity"}));
  throw Error(EXIT_USAGE, "unknown command: " + first);
}

int run(const std::vector<std::string>& v) {
  try {
    return dispatch(v);
  } catch (const Error& e) {
    std::cerr << "error: " << e.what() << "\n";
    return e.code;
  } catch (const std::exception&) {
    std::cerr << "error: internal failure\n";  // deliberately non-leaky
    return EXIT_CRYPTO;
  }
}

}  // namespace

#ifdef _WIN32
int main() {
  int argc = 0;
  LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &argc);
  std::vector<std::string> v;
  for (int i = 0; w && i < argc; ++i) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr);
    std::string s((size_t)std::max(n - 1, 0), '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w[i], -1, &s[0], n, nullptr, nullptr);
    v.push_back(s);
  }
  if (w) LocalFree(w);
  return run(v);
}
#else
int main(int argc, char** argv) { return run(std::vector<std::string>(argv, argv + argc)); }
#endif
