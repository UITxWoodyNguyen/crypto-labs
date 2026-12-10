#include "sig/cli.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <ostream>
#include <set>
#include <sstream>
#include <thread>

#include "sig/common.hpp"
#include "sig/encoding.hpp"
#include "sig/formula.hpp"
#include "sig/kat.hpp"
#include "sig/keys.hpp"
#include "sig/signer.hpp"

namespace sig {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

std::string usage_text() {
  return R"(sigtool - Lab 5: classical digital signatures (ECDSA P-256/P-384, RSA-PSS-3072)

USAGE
  sigtool keygen       --algo ALGO --pub PUB --priv PRIV [--key-format pem|der] [--force]
  sigtool sign         --algo ALGO --priv PRIV (--in FILE | --text "...") [--out SIG]
                       [--hash sha256|sha384] [--encode raw|der|hex|base64] [--sig-format raw|der]
  sigtool verify       --algo ALGO --pub PUB --sig SIG (--in FILE | --text "...")
                       [--hash sha256|sha384] [--encode raw|der|hex|base64] [--sig-format raw|der]
  sigtool batch-verify --algo ALGO --pub PUB (--manifest LIST.tsv | --dir DIR)
                       [--hash H] [--encode E] [--sig-format F] [--threads N]
  sigtool kat          --kat vectors.json            (also: sigtool --kat vectors.json)
  sigtool formula-demo                               (bonus: from-primitives ECDSA-P256 / RSA-PSS self-test)
  sigtool help

ALGO      ecdsa-p256 | ecdsa-p384 | rsa-pss-3072
HASH      sha256 (default, required) | sha384 (ecdsa-p384 and rsa-pss-3072 only)
KEYS      PKCS#8 private / SubjectPublicKeyInfo public, PEM or DER (loading auto-detects, override --key-format)
SIGNATURE --encode raw  : binary. ECDSA = r||s (IEEE P1363), RSA-PSS = 384-byte octet string   [default with --out]
          --encode der  : binary ASN.1 ECDSA-Sig-Value (ECDSA only)
          --encode hex|base64 : text, payload layout selected by --sig-format (default raw)   [hex = default on screen]
MANIFEST  one "<message-path><TAB><signature-path>" per line, '#' comments, paths relative to the manifest

EXIT CODES
  0 OK/valid  1 signature invalid  2 usage  3 I/O  4 bad key  5 algorithm/key mismatch
  6 unsupported  7 malformed signature  8 hash not allowed for algorithm  9 internal
)";
}

namespace {

// ------------------------------------------------------------------ option parsing ----------
const std::set<std::string> kValueOpts = {"--algo", "--hash", "--in", "--text", "--out", "--pub", "--priv", "--key",
                                           "--sig", "--encode", "--sig-format", "--key-format", "--kat", "--manifest",
                                           "--dir", "--threads"};
const std::set<std::string> kFlagOpts = {"--verbose", "--force", "--help"};

struct Options {
  std::map<std::string, std::string> kv;
  std::set<std::string> flags;
  bool has(const std::string& k) const { return kv.count(k) != 0; }
  std::string get(const std::string& k, const std::string& def = "") const {
    auto it = kv.find(k);
    return it == kv.end() ? def : it->second;
  }
  std::string req(const std::string& k) const {
    auto it = kv.find(k);
    if (it == kv.end()) throw SigError(ExitCode::Usage, "missing required option " + k);
    return it->second;
  }
  bool flag(const std::string& k) const { return flags.count(k) != 0; }
};

Options parse_options(const std::vector<std::string>& a, std::size_t start) {
  Options o;
  for (std::size_t i = start; i < a.size(); ++i) {
    const std::string& k = a[i];
    if (kFlagOpts.count(k)) {
      o.flags.insert(k);
    } else if (kValueOpts.count(k)) {
      if (i + 1 >= a.size()) throw SigError(ExitCode::Usage, "option " + k + " needs a value");
      if (o.kv.count(k)) throw SigError(ExitCode::Usage, "option " + k + " given more than once");
      o.kv[k] = a[++i];
    } else {
      throw SigError(ExitCode::Usage, "unknown option '" + k + "'");
    }
  }
  return o;
}

Bytes get_input(const Options& o) {
  const bool f = o.has("--in"), t = o.has("--text");
  if (f == t) throw SigError(ExitCode::Usage, "exactly one of --in FILE or --text \"...\" is required");
  if (t) {
    const std::string s = o.get("--text");
    if (!is_valid_utf8(s)) throw SigError(ExitCode::Usage, "--text is not valid UTF-8");
    return Bytes(s.begin(), s.end());
  }
  return read_file(o.get("--in"));
}

struct Spec {
  Algo algo;
  Hash hash;
};

Spec get_spec(const Options& o) {
  Spec s{parse_algo(o.req("--algo")), parse_hash(o.get("--hash", "sha256"))};
  check_hash_policy(s.algo, s.hash);
  return s;
}

void log(const Options& o, std::ostream& err, const std::string& m) {
  if (o.flag("--verbose")) err << "[verbose] " << m << "\n";
}

double since_ms(Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); }

// ------------------------------------------------------------------ commands ----------------
int cmd_keygen(const Options& o, std::ostream& out, std::ostream& err) {
  const Algo algo = parse_algo(o.req("--algo"));
  const std::string pub_path = o.req("--pub"), priv_path = o.req("--priv");
  KeyFormat kf = parse_key_format(o.get("--key-format", "pem"));
  if (kf == KeyFormat::Auto) kf = KeyFormat::Pem;
  if (pub_path == priv_path) throw SigError(ExitCode::Usage, "--pub and --priv must be different files");
  if (!o.flag("--force")) {
    for (const std::string& p : {pub_path, priv_path}) {
      std::error_code ec;
      if (fs::exists(fs::u8path(p), ec)) throw SigError(ExitCode::Io, "'" + p + "' already exists (use --force to overwrite)");
    }
  }
  const auto t0 = Clock::now();
  const PKey key = generate_key(algo);
  log(o, err, "key generation took " + std::to_string(since_ms(t0)) + " ms");
  write_file(priv_path, encode_private_key(key, kf), /*private_file=*/true, true);
  write_file(pub_path, encode_public_key(key, kf), false, true);
  out << "generated " << algo_name(algo) << " key pair\n"
      << "  private key : " << priv_path << "  (secret - mode 0600 on POSIX)\n"
      << "  public key  : " << pub_path << "\n"
      << "  fingerprint : sha256:" << public_key_fingerprint(key) << "\n";
  return 0;
}

int cmd_sign(const Options& o, std::ostream& out, std::ostream& err) {
  const Spec sp = get_spec(o);
  const KeyFormat kf = parse_key_format(o.get("--key-format", "auto"));
  const SigEncoding enc = o.has("--encode") ? parse_encoding(o.get("--encode")) : (o.has("--out") ? SigEncoding::Raw : SigEncoding::Hex);
  const SigFormat fmt = parse_sig_format(o.get("--sig-format", "raw"));
  if (!o.has("--out") && (enc == SigEncoding::Raw || enc == SigEncoding::Der))
    throw SigError(ExitCode::Usage, "binary signature output needs --out FILE (use --encode hex|base64 for the terminal)");
  if (!is_ecdsa(sp.algo) && (enc == SigEncoding::Der || fmt == SigFormat::Der))
    throw SigError(ExitCode::Unsupported, "RSA-PSS signatures have no DER form; use --encode raw|hex|base64");
  const Bytes msg = get_input(o);
  if (o.has("--priv") && o.has("--key"))
    throw SigError(ExitCode::Usage, "specify either --priv or --key, not both");
  const std::string priv_path = o.has("--priv") ? o.req("--priv") : o.req("--key");
  const PKey priv = load_private_key(read_file(priv_path), kf, sp.algo);
  const auto t0 = Clock::now();
  const Bytes raw = make_signer(priv, sp.algo, sp.hash)->sign(msg);
  log(o, err, algo_name(sp.algo) + "/" + hash_name(sp.hash) + " signed " + std::to_string(msg.size()) + " bytes in " +
                  std::to_string(since_ms(t0)) + " ms; signature " + std::to_string(raw.size()) + " bytes");
  const Bytes wire = encode_signature(sp.algo, raw, enc, fmt);
  if (o.has("--out")) {
    write_file(o.get("--out"), wire, false, true);
    out << "signature written to " << o.get("--out") << "\n";
  } else {
    out << std::string(wire.begin(), wire.end());
  }
  return 0;
}

int cmd_verify(const Options& o, std::ostream& out, std::ostream& err) {
  const Spec sp = get_spec(o);
  const KeyFormat kf = parse_key_format(o.get("--key-format", "auto"));
  const SigEncoding enc = o.has("--encode") ? parse_encoding(o.get("--encode")) : SigEncoding::Raw;
  const SigFormat fmt = parse_sig_format(o.get("--sig-format", "raw"));
  const Bytes msg = get_input(o);
  if (o.has("--pub") && o.has("--key"))
    throw SigError(ExitCode::Usage, "specify either --pub or --key, not both");
  const std::string pub_path = o.has("--pub") ? o.req("--pub") : o.req("--key");
  const PKey pub = load_public_key(read_file(pub_path), kf, sp.algo);
  const Bytes raw = decode_signature(sp.algo, read_file(o.req("--sig")), enc, fmt);
  const auto t0 = Clock::now();
  const bool ok = make_verifier(pub, sp.algo, sp.hash)->verify(msg, raw);
  log(o, err, "verification took " + std::to_string(since_ms(t0)) + " ms; key sha256:" + public_key_fingerprint(pub));
  if (ok) {
    out << "OK: signature is valid\n";
    return 0;
  }
  // One generic message for every kind of failure: no oracle about *why* verification failed.
  err << "FAIL: signature verification failed\n";
  return static_cast<int>(ExitCode::VerifyFailed);
}

struct BatchItem {
  std::string msg, sig, detail;
  enum Status { Pending, Valid, Invalid, Error } status = Pending;
  ExitCode code = ExitCode::Ok;
};

std::vector<BatchItem> load_manifest(const std::string& path) {
  const Bytes raw = read_file(path, 64u * 1024u * 1024u);
  const fs::path base = fs::u8path(path).parent_path();
  std::vector<BatchItem> items;
  std::istringstream in(std::string(raw.begin(), raw.end()));
  std::string line;
  for (int ln = 1; std::getline(in, line); ++ln) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    const std::size_t tab = line.find('\t');
    if (tab == std::string::npos || tab == 0 || tab + 1 >= line.size())
      throw SigError(ExitCode::Usage, "manifest line " + std::to_string(ln) + ": expected '<message><TAB><signature>'");
    auto resolve = [&](const std::string& p) {
      const fs::path q = fs::u8path(p);
      return (q.is_absolute() ? q : base / q).u8string();
    };
    BatchItem it;
    it.msg = resolve(line.substr(0, tab));
    it.sig = resolve(line.substr(tab + 1));
    items.push_back(std::move(it));
  }
  return items;
}

std::vector<BatchItem> load_dir(const std::string& dir) {
  std::vector<std::string> names;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(fs::u8path(dir), ec)) {
    if (!e.is_regular_file()) continue;
    const std::string n = e.path().u8string();
    if (n.size() > 4 && n.compare(n.size() - 4, 4, ".sig") == 0) continue;
    if (fs::exists(fs::u8path(n + ".sig"))) names.push_back(n);
  }
  if (ec) throw SigError(ExitCode::Io, "cannot read directory '" + dir + "'");
  std::sort(names.begin(), names.end());
  std::vector<BatchItem> items;
  for (const std::string& n : names) {
    BatchItem it;
    it.msg = n;
    it.sig = n + ".sig";
    items.push_back(std::move(it));
  }
  return items;
}

int cmd_batch(const Options& o, std::ostream& out, std::ostream& err) {
  const Spec sp = get_spec(o);
  const KeyFormat kf = parse_key_format(o.get("--key-format", "auto"));
  const SigEncoding enc = o.has("--encode") ? parse_encoding(o.get("--encode")) : SigEncoding::Raw;
  const SigFormat fmt = parse_sig_format(o.get("--sig-format", "raw"));
  if (o.has("--manifest") == o.has("--dir")) throw SigError(ExitCode::Usage, "exactly one of --manifest or --dir is required");
  int threads = 1;
  if (o.has("--threads")) {
    try {
      threads = std::stoi(o.get("--threads"));
    } catch (...) {
      threads = 0;
    }
    if (threads < 1 || threads > 64) throw SigError(ExitCode::Usage, "--threads must be in 1..64");
  }
  if (o.has("--pub") && o.has("--key"))
    throw SigError(ExitCode::Usage, "specify either --pub or --key, not both");
  const std::string pub_path = o.has("--pub") ? o.req("--pub") : o.req("--key");
  const Bytes pub_bytes = read_file(pub_path);
  (void)load_public_key(pub_bytes, kf, sp.algo);  // fail early (exit 4/5) on a bad key
  std::vector<BatchItem> items = o.has("--manifest") ? load_manifest(o.get("--manifest")) : load_dir(o.get("--dir"));
  if (items.empty()) throw SigError(ExitCode::Usage, "no (message, signature) pairs found");

  std::atomic<std::size_t> next{0};
  const auto t0 = Clock::now();
  auto worker = [&]() {
    std::unique_ptr<Verifier> ver;  // one verifier per thread
    std::string key_err;
    try {
      ver = make_verifier(load_public_key(pub_bytes, kf, sp.algo), sp.algo, sp.hash);
    } catch (const std::exception& e) {
      key_err = e.what();
    }
    for (;;) {
      const std::size_t i = next.fetch_add(1);
      if (i >= items.size()) break;
      BatchItem& it = items[i];
      if (!ver) { it.status = BatchItem::Error; it.code = ExitCode::BadKey; it.detail = key_err; continue; }
      try {
        const Bytes raw = decode_signature(sp.algo, read_file(it.sig), enc, fmt);
        it.status = ver->verify(read_file(it.msg), raw) ? BatchItem::Valid : BatchItem::Invalid;
        if (it.status == BatchItem::Invalid) it.code = ExitCode::VerifyFailed;
      } catch (const SigError& e) {
        it.status = BatchItem::Error;
        it.code = e.code();
        it.detail = e.what();
      } catch (const std::exception& e) {
        it.status = BatchItem::Error;
        it.code = ExitCode::Internal;
        it.detail = e.what();
      }
    }
  };
  std::vector<std::thread> pool;
  for (int t = 1; t < threads; ++t) pool.emplace_back(worker);
  worker();
  for (auto& t : pool) t.join();
  const double ms = since_ms(t0);

  std::size_t valid = 0, invalid = 0, errors = 0;
  bool any_bad_sig = false;
  for (const BatchItem& it : items) {
    if (it.status == BatchItem::Valid) { ++valid; out << "[PASS] " << it.msg << "\n"; }
    else if (it.status == BatchItem::Invalid) { ++invalid; out << "[FAIL] " << it.msg << "  (signature invalid)\n"; }
    else {
      ++errors;
      any_bad_sig = any_bad_sig || it.code == ExitCode::BadSignature;
      out << "[ERR ] " << it.msg << "  (" << exit_code_name(it.code) << ": " << it.detail << ")\n";
    }
  }
  out << "\nbatch: " << items.size() << " entries, " << valid << " valid, " << invalid << " invalid, " << errors << " errors, "
      << ms << " ms, " << (items.size() * 1000.0 / (ms > 0 ? ms : 1)) << " verifications/s (" << threads << " thread(s))\n";
  log(o, err, "algo " + algo_name(sp.algo) + " hash " + hash_name(sp.hash));
  if (invalid > 0 || any_bad_sig) return static_cast<int>(ExitCode::VerifyFailed);
  if (errors > 0) return static_cast<int>(ExitCode::Io);
  return 0;
}

int cmd_kat(const Options& o, std::ostream& out) {
  const KatSummary s = run_kat(o.req("--kat"), out, o.flag("--verbose"));
  return s.failed == 0 ? 0 : static_cast<int>(ExitCode::Internal);
}

int cmd_formula_demo(std::ostream& out) {
  bool all_ok = true;
  auto check = [&](const char* name, bool ok, double ms) {
    out << (ok ? "[PASS] " : "[FAIL] ") << name << "  (" << ms << " ms)\n";
    all_ok = all_ok && ok;
  };
  auto timed = [&](const char* name, auto&& fn) {
    const auto t0 = Clock::now();
    bool ok = false;
    try { ok = fn(); } catch (const std::exception& e) { out << "       exception: " << e.what() << "\n"; }
    check(name, ok, since_ms(t0));
  };
  out << "Formula-level (from primitives) vs library implementations - educational, variable-time code\n";
  timed("P-256 constants: G on curve, n*G = infinity", [] { formula::self_check_p256(); return true; });

  const PKey ek = generate_key(Algo::EcdsaP256);
  const Bytes scalar = ec_private_scalar(ek, Algo::EcdsaP256), point = ec_public_point_uncompressed(ek);
  const Bytes msg = {'l', 'a', 'b', '5', ' ', 'f', 'o', 'r', 'm', 'u', 'l', 'a'};
  const auto lib_signer = make_signer(ek, Algo::EcdsaP256, Hash::Sha256);
  const auto lib_verifier = make_verifier(ek, Algo::EcdsaP256, Hash::Sha256);
  Bytes fsig, lsig;
  timed("ECDSA-P256: formula sign  -> library verify", [&] { fsig = formula::ecdsa_p256_sha256_sign(scalar, msg); return lib_verifier->verify(msg, fsig); });
  timed("ECDSA-P256: library sign  -> formula verify", [&] { lsig = lib_signer->sign(msg); return formula::ecdsa_p256_sha256_verify(point, msg, lsig); });
  timed("ECDSA-P256: RFC 6979 determinism (formula == library, bit-exact)", [&] { return fsig == lsig; });
  timed("ECDSA-P256: formula verify rejects modified message", [&] { return !formula::ecdsa_p256_sha256_verify(point, Bytes{'x'}, lsig); });

  const PKey rk = generate_key(Algo::RsaPss3072);
  const auto rl_signer = make_signer(rk, Algo::RsaPss3072, Hash::Sha256);
  const auto rl_verifier = make_verifier(rk, Algo::RsaPss3072, Hash::Sha256);
  timed("RSA-PSS-3072: formula (modexp + EMSA-PSS) sign -> OpenSSL verify", [&] { return rl_verifier->verify(msg, formula::rsa_pss_sha256_sign(rk, msg)); });
  timed("RSA-PSS-3072: OpenSSL sign -> formula verify", [&] { return formula::rsa_pss_sha256_verify(rk, msg, rl_signer->sign(msg)); });
  timed("RSA-PSS-3072: formula verify rejects modified message", [&] { return !formula::rsa_pss_sha256_verify(rk, Bytes{'x'}, rl_signer->sign(msg)); });
  out << (all_ok ? "\nformula-demo: ALL PASS\n" : "\nformula-demo: FAILURES\n");
  return all_ok ? 0 : static_cast<int>(ExitCode::Internal);
}

}  // namespace

int run_cli(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
  try {
    if (args.empty()) {
      err << usage_text();
      return static_cast<int>(ExitCode::Usage);
    }
    const std::string cmd = args[0];
    if (cmd == "help" || cmd == "--help" || cmd == "-h") {
      out << usage_text();
      return 0;
    }
    const bool legacy_kat = (cmd == "--kat");  // "mytool --kat vectors.json" (course CLI standard)
    const Options o = parse_options(args, legacy_kat ? 0 : 1);
    if (o.flag("--help")) {
      out << usage_text();
      return 0;
    }
    if (legacy_kat || cmd == "kat") return cmd_kat(o, out);
    if (cmd == "keygen") return cmd_keygen(o, out, err);
    if (cmd == "sign") return cmd_sign(o, out, err);
    if (cmd == "verify") return cmd_verify(o, out, err);
    if (cmd == "batch-verify") return cmd_batch(o, out, err);
    if (cmd == "formula-demo") return cmd_formula_demo(out);
    err << "sigtool: unknown command '" << cmd << "'\n\n" << usage_text();
    return static_cast<int>(ExitCode::Usage);
  } catch (const SigError& e) {
    err << "sigtool: error[" << static_cast<int>(e.code()) << " " << exit_code_name(e.code()) << "]: " << e.what() << "\n";
    return static_cast<int>(e.code());
  } catch (const std::exception& e) {
    err << "sigtool: error[9 INTERNAL]: " << e.what() << "\n";
    return static_cast<int>(ExitCode::Internal);
  }
}

}  // namespace sig
