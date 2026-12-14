#include "pq/cli.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <map>
#include <memory>
#include <ostream>
#include <set>
#include <sstream>
#include <thread>

#include "pq/cert.hpp"
#include "pq/common.hpp"
#include "pq/dsa.hpp"
#include "pq/encoding.hpp"
#include "pq/formula_mlkem.hpp"
#include "pq/kat.hpp"
#include "pq/kem.hpp"
#include "pq/keys.hpp"

using namespace std;

namespace pq {

namespace fs = filesystem;
using Clock = chrono::steady_clock;

string usage_text() {
  return R"(pqtool - Lab 6: post-quantum signatures (ML-DSA, FIPS 204) and KEMs (ML-KEM, FIPS 203)

USAGE
  pqtool params                                   table of parameter sets, security levels and sizes
  pqtool keygen   --algo ALGO --pub PUB --priv PRIV [--key-format pem|der] [--force]
  pqtool sign     --algo mldsa-N --priv PRIV (--in FILE | --text "...") [--out SIG] [--encode raw|hex|base64]
                  [--ctx "context"] [--deterministic]
  pqtool verify   --algo mldsa-N --pub PUB --sig SIG (--in FILE | --text "...") [--encode raw|hex|base64] [--ctx "context"]
  pqtool batch-verify --algo mldsa-N --pub PUB (--manifest LIST.tsv | --dir DIR) [--encode E] [--ctx C] [--threads N]
  pqtool encaps   --algo mlkem-N --pub PUB --ct CT [--ss SS] [--encode raw|hex|base64]
  pqtool decaps   --algo mlkem-N --priv PRIV --ct CT [--ss SS] [--expect SS_FILE] [--encode raw|hex|base64]
  pqtool batch-encaps --algo mlkem-N --pub PUB --count N --outdir DIR
  pqtool batch-decaps --algo mlkem-N --priv PRIV --dir DIR [--threads N]       (ct_*.bin, optional matching ss_*.bin)
  pqtool cert-issue  --ca-priv CA.priv --subject NAME --subject-pub PUB --out cert.json
                  [--ca-algo mldsa-44] [--subject-algo mldsa-44] [--issuer PQ-CA] [--valid-days 365] [--now UNIX] [--deterministic]
  pqtool cert-verify --ca-pub CA.pub --cert cert.json [--ca-algo mldsa-44] [--expect-issuer NAME] [--now UNIX]
  pqtool cert-show   --cert cert.json
  pqtool kat      --kat vectors.json              (also: pqtool --kat vectors.json)
  pqtool formula-demo                             (bonus: from-primitives ML-KEM vs OpenSSL, bit-for-bit)

ALGO       mldsa-44 | mldsa-65 | mldsa-87 | mlkem-512 | mlkem-768 | mlkem-1024
KEYS       PKCS#8 private / SubjectPublicKeyInfo public, PEM or DER (loading auto-detects)
SIGNATURE  raw (default with --out) | hex (default on screen) | base64.  CIPHERTEXT: binary by default.
NOTE       ML-KEM decapsulation uses implicit rejection: a modified ciphertext gives an unrelated secret, not an error.
           Use --expect to turn a secret mismatch into exit code 1.

EXIT CODES
  0 ok  1 invalid signature / secret mismatch  2 usage  3 I/O  4 bad key  5 algorithm/key mismatch  6 unsupported
  7 malformed signature or ciphertext  8 context > 255 bytes  9 internal  10 invalid certificate
)";
}

namespace {

const set<string> kValueOpts = {"--algo", "--pub", "--priv", "--in", "--text", "--out", "--sig", "--ct", "--ss", "--expect", "--ctx",
                                "--encode", "--key-format", "--kat", "--manifest", "--dir", "--outdir", "--count", "--threads",
                                "--subject", "--issuer", "--subject-pub", "--subject-algo", "--ca-priv", "--ca-pub", "--ca-algo",
                                "--cert", "--valid-days", "--now", "--expect-issuer"};
const set<string> kFlagOpts = {"--verbose", "--force", "--deterministic", "--help"};

struct Options {
  map<string, string> kv;
  set<string> flags;
  bool has(const string& k) const { return kv.count(k) != 0; }
  string get(const string& k, const string& d = "") const { auto it = kv.find(k); return it == kv.end() ? d : it->second; }
  string req(const string& k) const {
    auto it = kv.find(k);
    if (it == kv.end()) throw PqError(ExitCode::Usage, "missing required option " + k);
    return it->second;
  }
  bool flag(const string& k) const { return flags.count(k) != 0; }
};

Options parse_options(const vector<string>& a, size_t start) {
  Options o;
  for (size_t i = start; i < a.size(); ++i) {
    const string& k = a[i];
    if (kFlagOpts.count(k)) {
      o.flags.insert(k);
    } else if (kValueOpts.count(k)) {
      if (i + 1 >= a.size()) throw PqError(ExitCode::Usage, "option " + k + " needs a value");
      if (o.kv.count(k)) throw PqError(ExitCode::Usage, "option " + k + " given more than once");
      o.kv[k] = a[++i];
    } else {
      throw PqError(ExitCode::Usage, "unknown option '" + k + "'");
    }
  }
  return o;
}

Bytes get_input(const Options& o) {
  const bool f = o.has("--in"), t = o.has("--text");
  if (f == t) throw PqError(ExitCode::Usage, "exactly one of --in FILE or --text \"...\" is required");
  if (t) {
    const string s = o.get("--text");
    if (!is_valid_utf8(s)) throw PqError(ExitCode::Usage, "--text is not valid UTF-8");
    return Bytes(s.begin(), s.end());
  }
  return read_file(o.get("--in"));
}

Bytes get_context(const Options& o) {
  const string s = o.get("--ctx");
  if (!is_valid_utf8(s)) throw PqError(ExitCode::Usage, "--ctx is not valid UTF-8");
  if (s.size() > kMaxContextBytes) throw PqError(ExitCode::BadContext, "context string is longer than 255 bytes");
  return Bytes(s.begin(), s.end());
}

Algo sig_algo(const Options& o, const char* key = "--algo", const char* def = nullptr) {
  const Algo a = parse_algo(def && !o.has(key) ? string(def) : o.req(key));
  if (!is_signature(a)) throw PqError(ExitCode::AlgoMismatch, algo_name(a) + " is a KEM; this command needs mldsa-44|65|87");
  return a;
}
Algo kem_algo(const Options& o) {
  const Algo a = parse_algo(o.req("--algo"));
  if (!is_kem(a)) throw PqError(ExitCode::AlgoMismatch, algo_name(a) + " is a signature scheme; this command needs mlkem-512|768|1024");
  return a;
}

Bytes encode_out(const Bytes& raw, Encoding e) {
  string t;
  switch (e) {
    case Encoding::Raw:
    case Encoding::Default: return raw;
    case Encoding::Hex: t = to_hex(raw) + "\n"; break;
    case Encoding::Base64: t = to_base64(raw) + "\n"; break;
  }
  return Bytes(t.begin(), t.end());
}
Bytes decode_in(const Bytes& wire, Encoding e) {
  try {
    if (e == Encoding::Hex) return from_hex(string(wire.begin(), wire.end()));
    if (e == Encoding::Base64) return from_base64(string(wire.begin(), wire.end()));
  } catch (const PqError& err) {
    throw PqError(ExitCode::BadSignature, string("malformed text encoding: ") + err.what());
  }
  return wire;
}

double since_us(Clock::time_point t0) { return chrono::duration<double, micro>(Clock::now() - t0).count(); }
void vlog(const Options& o, ostream& err, const string& m) {
  if (o.flag("--verbose")) err << "[verbose] " << m << "\n";
}

int64_t now_unix(const Options& o) {
  if (o.has("--now")) {
    try { return stoll(o.get("--now")); } catch (...) { throw PqError(ExitCode::Usage, "--now must be a unix timestamp"); }
  }
  return static_cast<int64_t>(time(nullptr));
}

// ------------------------------------------------------------------ commands -------------------------------
int cmd_params(ostream& out) {
  out << left << setw(12) << "algo" << setw(7) << "level" << setw(10) << "~classical" << right << setw(9) << "public"
      << setw(9) << "secret" << setw(11) << "sig/ct" << setw(8) << "ss" << "\n";
  for (Algo a : all_algos()) {
    const ParamInfo& p = info(a);
    out << left << setw(12) << p.cli_name << setw(7) << p.nist_level << setw(10) << p.classical_eq << right << setw(9) << p.public_key
        << setw(9) << p.secret_key << setw(11) << p.output << setw(8) << p.shared_secret << "\n";
  }
  out << "(bytes; secret = expanded sk/dk; sig/ct = signature (ML-DSA) or ciphertext (ML-KEM); for comparison: ECDSA-P256 sig 64, RSA-3072 sig/ct 384)\n";
  return 0;
}

int cmd_keygen(const Options& o, ostream& out, ostream& err) {
  const Algo algo = parse_algo(o.req("--algo"));
  const string pub = o.req("--pub"), priv = o.req("--priv");
  KeyFormat kf = parse_key_format(o.get("--key-format", "pem"));
  if (kf == KeyFormat::Auto) kf = KeyFormat::Pem;
  if (pub == priv) throw PqError(ExitCode::Usage, "--pub and --priv must be different files");
  if (!o.flag("--force"))
    for (const string& p : {pub, priv}) {
      error_code ec;
      if (fs::exists(fs::u8path(p), ec)) throw PqError(ExitCode::Io, "'" + p + "' already exists (use --force to overwrite)");
    }
  const auto t0 = Clock::now();
  const PKey key = generate_key(algo);
  vlog(o, err, "key generation took " + to_string(since_us(t0)) + " us");
  write_file(priv, encode_private_key(key, kf), true, true);
  write_file(pub, encode_public_key(key, kf), false, true);
  out << "generated " << algo_name(algo) << " (NIST level " << info(algo).nist_level << ") key pair\n"
      << "  private key : " << priv << "  (secret, mode 0600 on POSIX)\n  public key  : " << pub << " (" << info(algo).public_key << " raw bytes)\n"
      << "  fingerprint : sha256:" << public_key_fingerprint(key) << "\n";
  return 0;
}

int cmd_sign(const Options& o, ostream& out, ostream& err) {
  const Algo algo = sig_algo(o);
  const Encoding enc = o.has("--encode") ? parse_encoding(o.get("--encode")) : (o.has("--out") ? Encoding::Raw : Encoding::Hex);
  if (!o.has("--out") && enc == Encoding::Raw) throw PqError(ExitCode::Usage, "binary signature output needs --out FILE (use --encode hex|base64 for the terminal)");
  const Bytes msg = get_input(o);
  SignOptions so;
  so.context = get_context(o);
  so.deterministic = o.flag("--deterministic");
  const PKey priv = load_private_key(read_file(o.req("--priv")), parse_key_format(o.get("--key-format", "auto")), algo);
  const auto t0 = Clock::now();
  const Bytes sig = dsa_sign(priv, algo, msg, so);
  vlog(o, err, algo_name(algo) + " signed " + to_string(msg.size()) + " bytes in " + to_string(since_us(t0)) + " us (" + (so.deterministic ? "deterministic" : "hedged") + "); signature " + to_string(sig.size()) + " bytes");
  const Bytes wire = encode_out(sig, enc);
  if (o.has("--out")) {
    write_file(o.get("--out"), wire, false, true);
    out << "signature written to " << o.get("--out") << " (" << sig.size() << " bytes)\n";
  } else {
    out << string(wire.begin(), wire.end());
  }
  return 0;
}

int cmd_verify(const Options& o, ostream& out, ostream& err) {
  const Algo algo = sig_algo(o);
  const Encoding enc = o.has("--encode") ? parse_encoding(o.get("--encode")) : Encoding::Raw;
  const Bytes msg = get_input(o);
  const Bytes ctx = get_context(o);
  const PKey pub = load_public_key(read_file(o.req("--pub")), parse_key_format(o.get("--key-format", "auto")), algo);
  const Bytes sig = decode_in(read_file(o.req("--sig")), enc);
  const auto t0 = Clock::now();
  const bool ok = dsa_verify(pub, algo, msg, sig, ctx);
  vlog(o, err, "verification took " + to_string(since_us(t0)) + " us; key sha256:" + public_key_fingerprint(pub));
  if (ok) {
    out << "OK: signature is valid\n";
    return 0;
  }
  err << "FAIL: signature verification failed\n";  // one generic message, no oracle
  return static_cast<int>(ExitCode::VerifyFailed);
}

struct BatchItem {
  string msg, sig, detail;
  enum Status { Pending, Valid, Invalid, Error } status = Pending;
  ExitCode code = ExitCode::Ok;
};

vector<BatchItem> load_manifest(const string& path) {
  const Bytes raw = read_file(path, 64u * 1024u * 1024u);
  const fs::path base = fs::u8path(path).parent_path();
  vector<BatchItem> items;
  istringstream in(string(raw.begin(), raw.end()));
  string line;
  for (int ln = 1; getline(in, line); ++ln) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    const size_t tab = line.find('\t');
    if (tab == string::npos || tab == 0 || tab + 1 >= line.size())
      throw PqError(ExitCode::Usage, "manifest line " + to_string(ln) + ": expected '<message><TAB><signature>'");
    auto resolve = [&](const string& p) { const fs::path q = fs::u8path(p); return (q.is_absolute() ? q : base / q).u8string(); };
    BatchItem it;
    it.msg = resolve(line.substr(0, tab));
    it.sig = resolve(line.substr(tab + 1));
    items.push_back(std::move(it));
  }
  return items;
}

vector<BatchItem> load_sig_dir(const string& dir) {
  vector<string> names;
  error_code ec;
  for (const auto& e : fs::directory_iterator(fs::u8path(dir), ec)) {
    if (!e.is_regular_file()) continue;
    const string n = e.path().u8string();
    if (n.size() > 4 && n.compare(n.size() - 4, 4, ".sig") == 0) continue;
    if (fs::exists(fs::u8path(n + ".sig"))) names.push_back(n);
  }
  if (ec) throw PqError(ExitCode::Io, "cannot read directory '" + dir + "'");
  sort(names.begin(), names.end());
  vector<BatchItem> items;
  items.reserve(names.size());
  for (const string& n : names) {
    BatchItem it;
    it.msg = n;
    it.sig = n + ".sig";
    items.push_back(std::move(it));
  }
  return items;
}

int parse_threads(const Options& o) {
  int t = 1;
  if (o.has("--threads")) {
    try { t = stoi(o.get("--threads")); } catch (...) { t = 0; }
    if (t < 1 || t > 64) throw PqError(ExitCode::Usage, "--threads must be in 1..64");
  }
  return t;
}

int cmd_batch_verify(const Options& o, ostream& out) {
  const Algo algo = sig_algo(o);
  const Encoding enc = o.has("--encode") ? parse_encoding(o.get("--encode")) : Encoding::Raw;
  if (o.has("--manifest") == o.has("--dir")) throw PqError(ExitCode::Usage, "exactly one of --manifest or --dir is required");
  const Bytes ctx = get_context(o);
  const int threads = parse_threads(o);
  const KeyFormat kf = parse_key_format(o.get("--key-format", "auto"));
  const Bytes pub_bytes = read_file(o.req("--pub"));
  (void)load_public_key(pub_bytes, kf, algo);
  vector<BatchItem> items = o.has("--manifest") ? load_manifest(o.get("--manifest")) : load_sig_dir(o.get("--dir"));
  if (items.empty()) throw PqError(ExitCode::Usage, "no (message, signature) pairs found");
  atomic<size_t> next{0};
  const auto t0 = Clock::now();
  auto worker = [&]() {
    PKey pub;
    string key_err;
    try { pub = load_public_key(pub_bytes, kf, algo); } catch (const exception& e) { key_err = e.what(); }
    for (;;) {
      const size_t i = next.fetch_add(1);
      if (i >= items.size()) break;
      BatchItem& it = items[i];
      if (!pub) { it.status = BatchItem::Error; it.code = ExitCode::BadKey; it.detail = key_err; continue; }
      try {
        const Bytes sig = decode_in(read_file(it.sig), enc);
        it.status = dsa_verify(pub, algo, read_file(it.msg), sig, ctx) ? BatchItem::Valid : BatchItem::Invalid;
        if (it.status == BatchItem::Invalid) it.code = ExitCode::VerifyFailed;
      } catch (const PqError& e) { it.status = BatchItem::Error; it.code = e.code(); it.detail = e.what(); }
      catch (const exception& e) { it.status = BatchItem::Error; it.code = ExitCode::Internal; it.detail = e.what(); }
    }
  };
  vector<thread> pool;
  for (int t = 1; t < threads; ++t) pool.emplace_back(worker);
  worker();
  for (auto& t : pool) t.join();
  const double ms = since_us(t0) / 1000.0;
  size_t valid = 0, invalid = 0, errors = 0;
  bool bad_sig = false;
  for (const BatchItem& it : items) {
    if (it.status == BatchItem::Valid) { ++valid; out << "[PASS] " << it.msg << "\n"; }
    else if (it.status == BatchItem::Invalid) { ++invalid; out << "[FAIL] " << it.msg << "  (signature invalid)\n"; }
    else { ++errors; bad_sig = bad_sig || it.code == ExitCode::BadSignature; out << "[ERR ] " << it.msg << "  (" << exit_code_name(it.code) << ": " << it.detail << ")\n"; }
  }
  out << "\nbatch: " << items.size() << " entries, " << valid << " valid, " << invalid << " invalid, " << errors << " errors, " << ms << " ms, "
      << (items.size() * 1000.0 / (ms > 0 ? ms : 1)) << " verifications/s (" << threads << " thread(s))\n";
  if (invalid > 0 || bad_sig) return static_cast<int>(ExitCode::VerifyFailed);
  return errors > 0 ? static_cast<int>(ExitCode::Io) : 0;
}

int cmd_encaps(const Options& o, ostream& out) {
  const Algo algo = kem_algo(o);
  const Encoding enc = o.has("--encode") ? parse_encoding(o.get("--encode")) : Encoding::Raw;
  const PKey pub = load_public_key(read_file(o.req("--pub")), parse_key_format(o.get("--key-format", "auto")), algo);
  const EncapsResult r = kem_encapsulate(pub, algo);
  write_file(o.req("--ct"), encode_out(r.ciphertext, enc), false, true);
  if (o.has("--ss")) {
    write_file(o.get("--ss"), encode_out(r.shared_secret, enc), true, true);
    out << "ciphertext (" << r.ciphertext.size() << " bytes) -> " << o.get("--ct") << "\nshared secret (32 bytes) -> " << o.get("--ss") << "\n";
  } else {
    out << "ciphertext (" << r.ciphertext.size() << " bytes) -> " << o.get("--ct") << "\nshared secret (hex): " << to_hex(r.shared_secret) << "\n";
  }
  return 0;
}

int cmd_decaps(const Options& o, ostream& out, ostream& err) {
  const Algo algo = kem_algo(o);
  const Encoding enc = o.has("--encode") ? parse_encoding(o.get("--encode")) : Encoding::Raw;
  const PKey priv = load_private_key(read_file(o.req("--priv")), parse_key_format(o.get("--key-format", "auto")), algo);
  const Bytes ct = decode_in(read_file(o.req("--ct")), enc);
  const auto t0 = Clock::now();
  const Bytes ss = kem_decapsulate(priv, algo, ct);
  vlog(o, err, "decapsulation took " + to_string(since_us(t0)) + " us");
  if (o.has("--ss")) {
    write_file(o.get("--ss"), encode_out(ss, enc), true, true);
    out << "shared secret (32 bytes) -> " << o.get("--ss") << "\n";
  } else if (!o.has("--expect")) {
    out << "shared secret (hex): " << to_hex(ss) << "\n";
  }
  if (o.has("--expect")) {
    const Bytes want = decode_in(read_file(o.get("--expect")), enc);
    if (!ct_equal(ss, want)) {
      err << "FAIL: shared secret mismatch (ciphertext modified, wrong private key or wrong expected value)\n";
      return static_cast<int>(ExitCode::VerifyFailed);
    }
    out << "OK: shared secret matches\n";
  }
  return 0;
}

string numbered(const string& prefix, size_t i, const char* ext) {
  ostringstream s;
  s << prefix << setw(5) << setfill('0') << i << ext;
  return s.str();
}

int cmd_batch_encaps(const Options& o, ostream& out) {
  const Algo algo = kem_algo(o);
  size_t count = 0;
  try { count = stoull(o.req("--count")); } catch (const PqError&) { throw; } catch (...) { throw PqError(ExitCode::Usage, "--count must be a positive integer"); }
  if (count == 0 || count > 1000000) throw PqError(ExitCode::Usage, "--count must be in 1..1000000");
  const fs::path dir = fs::u8path(o.req("--outdir"));
  error_code ec;
  fs::create_directories(dir, ec);
  const PKey pub = load_public_key(read_file(o.req("--pub")), parse_key_format(o.get("--key-format", "auto")), algo);
  const auto t0 = Clock::now();
  for (size_t i = 0; i < count; ++i) {
    const EncapsResult r = kem_encapsulate(pub, algo);
    write_file((dir / numbered("ct_", i, ".bin")).u8string(), r.ciphertext, false, true);
    write_file((dir / numbered("ss_", i, ".bin")).u8string(), r.shared_secret, true, true);
  }
  out << "wrote " << count << " ciphertexts + shared secrets to " << dir.u8string() << " in " << since_us(t0) / 1000.0 << " ms\n";
  return 0;
}

int cmd_batch_decaps(const Options& o, ostream& out) {
  const Algo algo = kem_algo(o);
  const int threads = parse_threads(o);
  const KeyFormat kf = parse_key_format(o.get("--key-format", "auto"));
  const Bytes priv_bytes = read_file(o.req("--priv"));
  (void)load_private_key(priv_bytes, kf, algo);
  const fs::path dir = fs::u8path(o.req("--dir"));
  vector<string> cts;
  error_code ec;
  for (const auto& e : fs::directory_iterator(dir, ec)) {
    const string n = e.path().filename().u8string();
    if (e.is_regular_file() && n.rfind("ct_", 0) == 0 && n.size() > 4 && n.compare(n.size() - 4, 4, ".bin") == 0) cts.push_back(e.path().u8string());
  }
  if (ec || cts.empty()) throw PqError(ExitCode::Usage, "no ct_*.bin files found in '" + dir.u8string() + "'");
  sort(cts.begin(), cts.end());
  struct Res { double us = 0; int status = 0; };  // 0 = ok/no-check, 1 = match, 2 = mismatch, 3 = error
  vector<Res> res(cts.size());
  atomic<size_t> next{0};
  const auto t0 = Clock::now();
  auto worker = [&]() {
    PKey priv;
    try { priv = load_private_key(priv_bytes, kf, algo); } catch (...) {}
    for (;;) {
      const size_t i = next.fetch_add(1);
      if (i >= cts.size()) break;
      try {
        if (!priv) throw PqError(ExitCode::BadKey, "key");
        const Bytes ct = read_file(cts[i]);
        const auto s0 = Clock::now();
        const Bytes ss = kem_decapsulate(priv, algo, ct);
        res[i].us = since_us(s0);
        string sp = cts[i];
        const size_t pos = sp.rfind("ct_");
        sp.replace(pos, 3, "ss_");
        if (fs::exists(fs::u8path(sp))) res[i].status = ct_equal(ss, read_file(sp)) ? 1 : 2;
      } catch (const exception&) { res[i].status = 3; }
    }
  };
  vector<thread> pool;
  for (int t = 1; t < threads; ++t) pool.emplace_back(worker);
  worker();
  for (auto& t : pool) t.join();
  const double wall_ms = since_us(t0) / 1000.0;
  vector<double> us;
  size_t match = 0, mismatch = 0, errors = 0;
  for (const Res& r : res) {
    if (r.status == 3) { ++errors; continue; }
    us.push_back(r.us);
    match += r.status == 1;
    mismatch += r.status == 2;
  }
  sort(us.begin(), us.end());
  double sum = 0;
  for (double v : us) sum += v;
  const double mean = us.empty() ? 0 : sum / static_cast<double>(us.size());
  out << "batch decapsulation (" << algo_name(algo) << "): " << cts.size() << " ciphertexts, " << match << " matched expected secret, " << mismatch << " MISMATCHED, " << errors << " errors\n"
      << fixed << setprecision(2) << "  per-op latency: mean " << mean << " us, median " << (us.empty() ? 0 : us[us.size() / 2]) << " us, p95 "
      << (us.empty() ? 0 : us[static_cast<size_t>(0.95 * static_cast<double>(us.size() - 1))]) << " us, max " << (us.empty() ? 0 : us.back()) << " us\n"
      << "  wall time " << wall_ms << " ms with " << threads << " thread(s) => " << (static_cast<double>(cts.size()) * 1000.0 / (wall_ms > 0 ? wall_ms : 1)) << " decapsulations/s, "
      << (static_cast<double>(cts.size()) * 32.0 * 1000.0 / (wall_ms > 0 ? wall_ms : 1) / 1024.0) << " KiB/s of shared secret\n";
  return (mismatch > 0) ? static_cast<int>(ExitCode::VerifyFailed) : (errors > 0 ? static_cast<int>(ExitCode::Io) : 0);
}

int cmd_cert_issue(const Options& o, ostream& out) {
  CertIssueRequest r;
  r.ca_algo = sig_algo(o, "--ca-algo", "mldsa-44");
  r.subject_algo = parse_algo(o.get("--subject-algo", "mldsa-44"));
  r.subject = o.req("--subject");
  r.issuer = o.get("--issuer", "PQ-CA");
  if (!is_valid_utf8(r.subject) || !is_valid_utf8(r.issuer)) throw PqError(ExitCode::Usage, "subject/issuer must be valid UTF-8");
  int64_t days = 365;
  try { days = stoll(o.get("--valid-days", "365")); } catch (...) { throw PqError(ExitCode::Usage, "--valid-days must be an integer"); }
  if (days < 1 || days > 36500) throw PqError(ExitCode::Usage, "--valid-days must be in 1..36500");
  r.not_before = now_unix(o);
  r.not_after = r.not_before + days * 86400;
  r.deterministic = o.flag("--deterministic");
  const PKey ca = load_private_key(read_file(o.req("--ca-priv")), parse_key_format(o.get("--key-format", "auto")), r.ca_algo);
  const PKey subj = load_public_key(read_file(o.req("--subject-pub")), parse_key_format(o.get("--key-format", "auto")), r.subject_algo);
  r.ca_priv = &ca;
  r.subject_pub = &subj;
  const Json cert = issue_certificate(r);
  const string text = cert.dump(2) + "\n";
  write_file(o.req("--out"), Bytes(text.begin(), text.end()), false, true);
  out << "certificate for '" << r.subject << "' issued by '" << r.issuer << "' (" << algo_name(r.ca_algo) << ", valid " << days << " days) -> " << o.get("--out") << "\n";
  return 0;
}

Json read_cert(const string& path) {
  const Bytes raw = read_file(path, 4 * 1024 * 1024);
  try {
    return Json::parse(raw.begin(), raw.end());
  } catch (const Json::Exception& e) {
    throw PqError(ExitCode::CertInvalid, string("certificate is not valid JSON: ") + e.what());
  }
}

int cmd_cert_verify(const Options& o, ostream& out, ostream& err) {
  const Algo ca_algo = sig_algo(o, "--ca-algo", "mldsa-44");
  const PKey ca = load_public_key(read_file(o.req("--ca-pub")), parse_key_format(o.get("--key-format", "auto")), ca_algo);
  const Json cert = read_cert(o.req("--cert"));
  try {
    const CertCheck c = verify_certificate(cert, ca, ca_algo, now_unix(o), o.get("--expect-issuer"));
    out << "OK: certificate is valid\n  subject : " << c.subject << "\n  issuer  : " << c.issuer << "\n  key     : " << c.public_key_algo << " sha256:"
        << public_key_fingerprint(c.subject_key) << "\n  serial  : " << c.serial << "\n";
    return 0;
  } catch (const PqError& e) {
    if (e.code() == ExitCode::VerifyFailed) { err << "FAIL: " << e.what() << "\n"; return static_cast<int>(ExitCode::VerifyFailed); }
    throw;
  }
}

int cmd_cert_show(const Options& o, ostream& out) {
  const Json c = read_cert(o.req("--cert"));
  out << c.dump(2) << "\n(canonical to-be-signed bytes: " << (c.is_object() && c.contains("serial") ? "see 'pq::canonical_tbs'" : "n/a") << ")\n";
  return 0;
}

int cmd_formula_demo(ostream& out) {
  bool all = true;
  auto check = [&](const string& name, bool ok, double us) {
    out << (ok ? "[PASS] " : "[FAIL] ") << name << "  (" << us / 1000.0 << " ms)\n";
    all = all && ok;
  };
  out << "Formula-level ML-KEM (NTT, SampleNTT, CBD, FO transform) vs OpenSSL - educational, not audited\n";
  for (Algo a : {Algo::MlKem512, Algo::MlKem768, Algo::MlKem1024}) {
    const string n = algo_name(a);
    const Bytes d(32, 0x11), z(32, 0x22), m(32, 0x33);  // fixed TEST inputs for the cross-check only
    Bytes seed;
    seed.reserve(d.size() + z.size());
    seed.insert(seed.end(), d.begin(), d.end());
    seed.insert(seed.end(), z.begin(), z.end());
    try {
      auto t0 = Clock::now();
      const formula::MlKemKeyPair kp = formula::mlkem_keygen_internal(a, d, z);
      const PKey ref = generate_key_from_seed(a, seed);
      check(n + ": keygen ek/dk identical to OpenSSL", kp.ek == raw_public_key(ref) && kp.dk == raw_private_key(ref), since_us(t0));
      t0 = Clock::now();
      const formula::MlKemEncaps e = formula::mlkem_encaps_internal(a, kp.ek, m);
      const EncapsResult er = kem_encapsulate(import_public_raw(a, kp.ek), a, &m);
      check(n + ": encaps ct/ss identical to OpenSSL", e.ct == er.ciphertext && e.ss == er.shared_secret, since_us(t0));
      t0 = Clock::now();
      check(n + ": formula decaps recovers the secret", formula::mlkem_decaps_internal(a, kp.dk, e.ct) == e.ss, since_us(t0));
      Bytes bad = e.ct;
      bad[7] ^= 1;
      t0 = Clock::now();
      const Bytes f = formula::mlkem_decaps_internal(a, kp.dk, bad);
      check(n + ": implicit rejection identical to OpenSSL and != real secret", f == kem_decapsulate(ref, a, bad) && f != e.ss, since_us(t0));
    } catch (const exception& ex) {
      out << "[FAIL] " << n << ": exception " << ex.what() << "\n";
      all = false;
    }
  }
  out << (all ? "\nformula-demo: ALL PASS\n" : "\nformula-demo: FAILURES\n");
  return all ? 0 : static_cast<int>(ExitCode::Internal);
}

}  // namespace

int run_cli(const vector<string>& args, ostream& out, ostream& err) {
  try {
    if (args.empty()) { err << usage_text(); return static_cast<int>(ExitCode::Usage); }
    const string cmd = args[0];
    if (cmd == "help" || cmd == "--help" || cmd == "-h") { out << usage_text(); return 0; }
    const bool legacy_kat = (cmd == "--kat");
    const Options o = parse_options(args, legacy_kat ? 0 : 1);
    if (o.flag("--help")) { out << usage_text(); return 0; }
    if (cmd == "params") return cmd_params(out);
    if (legacy_kat || cmd == "kat") {
      require_pq_support();
      return run_kat(o.req("--kat"), out, o.flag("--verbose")).failed == 0 ? 0 : static_cast<int>(ExitCode::Internal);
    }
    if (cmd == "keygen") return cmd_keygen(o, out, err);
    if (cmd == "sign") return cmd_sign(o, out, err);
    if (cmd == "verify") return cmd_verify(o, out, err);
    if (cmd == "batch-verify") return cmd_batch_verify(o, out);
    if (cmd == "encaps") return cmd_encaps(o, out);
    if (cmd == "decaps") return cmd_decaps(o, out, err);
    if (cmd == "batch-encaps") return cmd_batch_encaps(o, out);
    if (cmd == "batch-decaps") return cmd_batch_decaps(o, out);
    if (cmd == "cert-issue") return cmd_cert_issue(o, out);
    if (cmd == "cert-verify") return cmd_cert_verify(o, out, err);
    if (cmd == "cert-show") return cmd_cert_show(o, out);
    if (cmd == "formula-demo") return cmd_formula_demo(out);
    err << "pqtool: unknown command '" << cmd << "'\n\n" << usage_text();
    return static_cast<int>(ExitCode::Usage);
  } catch (const PqError& e) {
    err << "pqtool: error[" << static_cast<int>(e.code()) << " " << exit_code_name(e.code()) << "]: " << e.what() << "\n";
    return static_cast<int>(e.code());
  } catch (const exception& e) {
    err << "pqtool: error[9 INTERNAL]: " << e.what() << "\n";
    return static_cast<int>(ExitCode::Internal);
  }
}

}  // namespace pq
