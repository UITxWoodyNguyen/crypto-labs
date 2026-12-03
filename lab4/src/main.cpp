// hashtool - Lab 4: hashing suite (SHA-2 / SHA-3 / SHAKE), X.509 verifier, KAT runner, benchmark.
// Fail-closed CLI: unknown options, unsupported algorithms or malformed input => non-zero exit.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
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
  hashtool bench --algo <alg> --in FILE [--io stream|mmap] [--runs 30] [--warmup-sec 2]
                [--size-label 1MB] [--os-label ubuntu] [--csv FILE] [--outlen N]
  hashtool --kat vectors.json [--verbose]
  hashtool --list-algos | --version | --help

Algorithms: sha224 sha256 sha384 sha512 sha3-224 sha3-256 sha3-384 sha3-512 shake128 shake256
(SHAKE requires --outlen <bytes>.  md5/sha1 need --allow-legacy and exist for attack demos only.)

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

  // Warm-up: stabilise page cache, allocator, CPU frequency (>= 1 pass).
  auto w0 = std::chrono::steady_clock::now();
  uint64_t size = 0;
  do { size = hash_file(algo, path, outlen, mode).bytes_processed; }
  while (std::chrono::duration<double>(std::chrono::steady_clock::now() - w0).count() < warm);

  std::ostringstream rows;
  const char* header = "os,algorithm,io_mode,size_label,size_bytes,run_id,elapsed_ms,throughput_mbps,cpu_ms\n";
  for (int i = 1; i <= runs; ++i) {
    double c0 = process_cpu_seconds();
    auto t0 = std::chrono::steady_clock::now();
    HashResult r = hash_file(algo, path, outlen, mode);
    double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    double cpu = process_cpu_seconds() - c0;
    char buf[320];
    std::snprintf(buf, sizeof buf, "%s,%s,%s,%s,%llu,%d,%.4f,%.2f,%.4f\n", os_label.c_str(), algo.name.c_str(),
                  io_label.c_str(), size_label.c_str(), (unsigned long long)size, i, el * 1000.0,
                  el > 0 ? ((double)r.bytes_processed / 1048576.0) / el : 0.0, cpu * 1000.0);
    rows << buf;
  }
  if (a.kv.count("csv")) {
    std::string p = a.get("csv");
    bool fresh = !std::filesystem::exists(u8path_of(p)) || std::filesystem::file_size(u8path_of(p)) == 0;
    std::ofstream f(u8path_of(p), std::ios::app | std::ios::binary);
    if (!f) throw Error(EXIT_IO, "cannot open CSV output: " + p);
    if (fresh) f << header;
    f << rows.str();
    if (!f) throw Error(EXIT_IO, "CSV write error");
  } else {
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
  if (first == "bench")
    return cmd_bench(parse_args(v, 2, {"algo", "in", "io", "runs", "warmup-sec", "size-label", "os-label", "csv", "outlen"}, {}));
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
