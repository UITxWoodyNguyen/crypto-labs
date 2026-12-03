#include "x509_parser.hpp"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <memory>
#include <openssl/asn1.h>
#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/objects.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

namespace lab4 {

using json = Json;

namespace {

struct X509Del { void operator()(X509* p) const { X509_free(p); } };
struct BioDel { void operator()(BIO* p) const { BIO_free_all(p); } };
struct Asn1TimeDel { void operator()(ASN1_TIME* p) const { ASN1_STRING_free(p); } };
using X509Ptr = std::unique_ptr<X509, X509Del>;
using BioPtr = std::unique_ptr<BIO, BioDel>;

// Replace non-printable bytes so attacker-controlled cert strings cannot inject
// control characters (log forging / terminal escapes) into our output.
std::string sanitize(const char* p, size_t n) {
  std::string s;
  for (size_t i = 0; i < n; ++i) {
    unsigned char c = static_cast<unsigned char>(p[i]);
    s += (c >= 0x20 && c < 0x7F) ? static_cast<char>(c) : '?';
  }
  return s;
}

std::string name_to_string(const X509_NAME* n) {
  BioPtr bio(BIO_new(BIO_s_mem()));
  if (!bio) return {};
  X509_NAME_print_ex(bio.get(), n, 0, XN_FLAG_RFC2253 & ~ASN1_STRFLGS_ESC_MSB);
  char* data = nullptr;
  long len = BIO_get_mem_data(bio.get(), &data);
  return len > 0 ? sanitize(data, static_cast<size_t>(len)) : std::string();
}

std::string oid_text(const ASN1_OBJECT* o) {
  char buf[128] = {0};
  OBJ_obj2txt(buf, sizeof buf, o, 1);
  return buf;
}

std::string asn1_time_iso(const ASN1_TIME* t) {
  struct tm tm;
  std::memset(&tm, 0, sizeof tm);
  if (!t || !ASN1_TIME_to_tm(t, &tm)) return "INVALID";
  char buf[64];
  std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02dZ", tm.tm_year + 1900, tm.tm_mon + 1,
                tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
  return buf;
}

std::string ip_to_string(const unsigned char* d, int n) {
  char buf[64];
  if (n == 4) {
    std::snprintf(buf, sizeof buf, "%u.%u.%u.%u", d[0], d[1], d[2], d[3]);
    return buf;
  }
  if (n == 16) {
    std::string s;
    for (int i = 0; i < 16; i += 2) {
      std::snprintf(buf, sizeof buf, "%x", (unsigned)((d[i] << 8) | d[i + 1]));
      s += buf;
      if (i < 14) s += ':';
    }
    return s;
  }
  return "<invalid-length-" + std::to_string(n) + ">";
}

// ---- strict DER TLV helpers ---------------------------------------------
// Reads one TLV header at p. Rejects indefinite and non-minimal lengths (DER).
bool read_tlv(const uint8_t* p, size_t n, size_t& hdr, size_t& len) {
  if (n < 2) return false;
  uint8_t l = p[1];
  if (l < 0x80) { hdr = 2; len = l; }
  else {
    size_t nb = l & 0x7F;
    if (nb == 0 || nb > 4 || n < 2 + nb) return false;  // 0x80 = BER indefinite => reject
    len = 0;
    for (size_t i = 0; i < nb; ++i) len = (len << 8) | p[2 + i];
    if (len < 0x80 || p[2] == 0) return false;  // non-minimal length encoding
    hdr = 2 + nb;
  }
  return hdr <= n && len <= n - hdr;
}

}  // namespace

Bytes extract_tbs_der(const Bytes& der) {
  size_t h1, l1;
  if (der.empty() || der[0] != 0x30 || !read_tlv(der.data(), der.size(), h1, l1)) return {};
  const uint8_t* in = der.data() + h1;
  size_t h2, l2;
  if (l1 == 0 || in[0] != 0x30 || !read_tlv(in, l1, h2, l2)) return {};
  return Bytes(in, in + h2 + l2);
}

namespace {

struct KuBit { uint32_t bit; const char* name; };
const KuBit kKu[] = {{0x0080, "digitalSignature"}, {0x0040, "nonRepudiation"},
                     {0x0020, "keyEncipherment"},  {0x0010, "dataEncipherment"},
                     {0x0008, "keyAgreement"},     {0x0004, "keyCertSign"},
                     {0x0002, "cRLSign"},          {0x0001, "encipherOnly"},
                     {0x8000, "decipherOnly"}};
const KuBit kEku[] = {{XKU_SSL_SERVER, "serverAuth"},     {XKU_SSL_CLIENT, "clientAuth"},
                      {XKU_SMIME, "emailProtection"},      {XKU_CODE_SIGN, "codeSigning"},
                      {XKU_OCSP_SIGN, "OCSPSigning"},      {XKU_TIMESTAMP, "timeStamping"},
                      {XKU_ANYEKU, "anyExtendedKeyUsage"}};

X509Ptr load_cert(const Bytes& data, std::string& format, bool& der_canonical) {
  static const char kPem[] = "-----BEGIN";
  bool is_pem = std::search(data.begin(), data.end(), kPem, kPem + sizeof(kPem) - 1) != data.end();
  der_canonical = true;
  X509Ptr x;
  if (is_pem) {
    format = "PEM";
    BioPtr bio(BIO_new_mem_buf(data.data(), static_cast<int>(data.size())));
    if (bio) x.reset(PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr));
  } else {
    format = "DER";
    const unsigned char* p = data.data();
    x.reset(d2i_X509(nullptr, &p, static_cast<long>(data.size())));
    if (x && static_cast<size_t>(p - data.data()) != data.size()) {
      ERR_clear_error();
      throw Error(EXIT_VERIFY, "malformed certificate: trailing data after DER structure");
    }
    if (x) {  // does re-encoding reproduce the exact input? (detects BER / non-canonical forms)
      unsigned char* out = nullptr;
      int n = i2d_X509(x.get(), &out);
      der_canonical = (n > 0 && static_cast<size_t>(n) == data.size() && std::memcmp(out, data.data(), data.size()) == 0);
      OPENSSL_free(out);
    }
  }
  if (!x) {
    ERR_clear_error();
    throw Error(EXIT_VERIFY, "malformed certificate: cannot parse as PEM/DER X.509");
  }
  return x;
}

bool is_weak_digest(int md_nid) {
  return md_nid == NID_md2 || md_nid == NID_md4 || md_nid == NID_md5 || md_nid == NID_sha1 ||
         md_nid == NID_mdc2;
}

}  // namespace

CertReport analyze_certificate(const Bytes& cert_data, const Bytes* issuer_data, const CertOptions& opt) {
  std::string fmt;
  bool der_canonical_input = true;
  X509Ptr x = load_cert(cert_data, fmt, der_canonical_input);

  json j;
  std::vector<std::string> errors, warnings;
  json checks = json::object();
  j["format"] = fmt;
  j["version"] = static_cast<long>(X509_get_version(x.get())) + 1;

  // Serial
  if (const ASN1_INTEGER* s = X509_get0_serialNumber(x.get())) {
    std::unique_ptr<BIGNUM, decltype(&BN_free)> bn(ASN1_INTEGER_to_BN(s, nullptr), BN_free);
    if (bn) {
      char* hx = BN_bn2hex(bn.get());
      j["serial_hex"] = hx ? hx : "";
      OPENSSL_free(hx);
    }
  }

  j["subject"] = name_to_string(X509_get_subject_name(x.get()));
  j["issuer"] = name_to_string(X509_get_issuer_name(x.get()));

  // ---- Subject Public Key Info ----
  json spki = json::object();
  EVP_PKEY* pkey = X509_get0_pubkey(x.get());
  {
    const X509_PUBKEY* pk = X509_get_X509_PUBKEY(x.get());
    const ASN1_OBJECT* ao = nullptr;
    if (pk && X509_PUBKEY_get0_param(const_cast<ASN1_OBJECT**>(&ao), nullptr, nullptr, nullptr, pk) == 1 && ao) {
      spki["algorithm"] = OBJ_nid2ln(OBJ_obj2nid(ao));
      spki["oid"] = oid_text(ao);
    }
  }
  if (!pkey) {
    errors.push_back("cannot decode SubjectPublicKeyInfo");
  } else {
    spki["key_type"] = EVP_PKEY_get0_type_name(pkey) ? EVP_PKEY_get0_type_name(pkey) : "unknown";
    int bits = EVP_PKEY_get_bits(pkey);
    spki["bits"] = bits;
    spki["security_bits"] = EVP_PKEY_get_security_bits(pkey);
    char curve[80] = {0};
    size_t clen = 0;
    if (EVP_PKEY_get_utf8_string_param(pkey, OSSL_PKEY_PARAM_GROUP_NAME, curve, sizeof curve, &clen) == 1)
      spki["curve"] = curve;
    BIGNUM* e = nullptr;
    if (EVP_PKEY_get_bn_param(pkey, OSSL_PKEY_PARAM_RSA_E, &e) == 1 && e) {
      char* dec = BN_bn2dec(e);
      spki["rsa_public_exponent"] = dec ? dec : "";
      OPENSSL_free(dec);
      BN_free(e);
    }
    ERR_clear_error();
    if (EVP_PKEY_is_a(pkey, "RSA") && bits < 2048 && !opt.allow_legacy)
      errors.push_back("RSA key shorter than 2048 bits violates CA/B Forum Baseline Requirements");
    if (EVP_PKEY_is_a(pkey, "EC") && bits < 256 && !opt.allow_legacy)
      errors.push_back("EC key weaker than P-256");
  }
  j["subject_public_key_info"] = spki;

  // ---- Signature algorithm (outer) vs tbsCertificate.signature (inner) ----
  const ASN1_BIT_STRING* sig = nullptr;
  const X509_ALGOR* outer = nullptr;
  X509_get0_signature(&sig, &outer, x.get());
  const X509_ALGOR* inner = X509_get0_tbs_sigalg(x.get());
  json salg = json::object();
  int md_nid = NID_undef, pk_nid = NID_undef;
  if (outer) {
    int sig_nid = OBJ_obj2nid(outer->algorithm);
    salg["name"] = OBJ_nid2ln(sig_nid);
    salg["oid"] = oid_text(outer->algorithm);
    if (OBJ_find_sigid_algs(sig_nid, &md_nid, &pk_nid) == 1) {
      salg["hash"] = md_nid != NID_undef ? OBJ_nid2sn(md_nid) : "none/implicit";
    }
  }
  bool alg_consistent = outer && inner && X509_ALGOR_cmp(outer, inner) == 0;
  salg["tbs_declared_oid"] = inner ? oid_text(inner->algorithm) : "";
  salg["consistent_with_tbs"] = alg_consistent;
  bool weak = is_weak_digest(md_nid);
  salg["weak_digest"] = weak;
  j["signature_algorithm"] = salg;
  checks["sig_alg_consistent_with_tbs"] = alg_consistent;
  if (!alg_consistent)
    errors.push_back("signatureAlgorithm differs from tbsCertificate.signature (algorithm substitution?)");
  if (weak) {
    std::string m = "certificate signed with a broken hash (" + std::string(OBJ_nid2sn(md_nid)) + ")";
    (opt.allow_legacy ? warnings : errors).push_back(m);
  }

  // ---- TBS integrity: canonical DER ----
  {
    unsigned char* der = nullptr;
    int dn = i2d_X509(x.get(), &der);
    Bytes full(der, der + (dn > 0 ? dn : 0));
    OPENSSL_free(der);
    Bytes orig_tbs = extract_tbs_der(full);
    unsigned char* re = nullptr;
    int rn = i2d_re_X509_tbs(x.get(), &re);
    Bytes re_tbs(re, re + (rn > 0 ? rn : 0));
    OPENSSL_free(re);
    bool tbs_ok = !orig_tbs.empty() && orig_tbs == re_tbs;
    checks["tbs_is_canonical_der"] = tbs_ok && der_canonical_input;
    checks["tbs_length_bytes"] = orig_tbs.size();
    if (!tbs_ok || !der_canonical_input)
      errors.push_back("TBSCertificate is not canonical DER (re-encoding differs from signed bytes)");
    // Fingerprint
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int mdl = 0;
    if (X509_digest(x.get(), EVP_sha256(), md, &mdl) == 1) j["fingerprint_sha256"] = to_hex(md, mdl);
    ERR_clear_error();
  }

  // ---- Validity ----
  {
    const ASN1_TIME* nb = X509_get0_notBefore(x.get());
    const ASN1_TIME* na = X509_get0_notAfter(x.get());
    std::unique_ptr<ASN1_TIME, Asn1TimeDel> now(ASN1_TIME_set(nullptr, std::time(nullptr)));
    int not_before_cmp = now ? ASN1_TIME_compare(nb, now.get()) : -2;
    int not_after_cmp = now ? ASN1_TIME_compare(na, now.get()) : -2;
    bool started = not_before_cmp == -1;
    bool not_expired = not_after_cmp == 1;
    json v = {{"not_before", asn1_time_iso(nb)}, {"not_after", asn1_time_iso(na)},
              {"currently_valid", started && not_expired}};
    int days = 0, secs = 0;
    if (now && ASN1_TIME_diff(&days, &secs, now.get(), na)) v["days_until_expiry"] = days;
    j["validity"] = v;
    checks["validity_ok"] = started && not_expired;
    if (!started) (opt.ignore_validity ? warnings : errors).push_back("certificate is not yet valid");
    if (!not_expired) (opt.ignore_validity ? warnings : errors).push_back("certificate has expired");
  }

  // ---- Key usage / EKU / BasicConstraints ----
  {
    uint32_t ku = X509_get_key_usage(x.get());
    if (ku == UINT32_MAX) j["key_usage"] = nullptr;
    else {
      json a = json::array();
      for (const auto& b : kKu) if (ku & b.bit) a.push_back(b.name);
      j["key_usage"] = a;
    }
    uint32_t eku = X509_get_extended_key_usage(x.get());
    if (eku == UINT32_MAX) j["extended_key_usage"] = nullptr;
    else {
      json a = json::array();
      for (const auto& b : kEku) if (eku & b.bit) a.push_back(b.name);
      j["extended_key_usage"] = a;
    }
    int ca = X509_check_ca(x.get());
    json bc = {{"is_ca", ca > 0}};
    long pl = X509_get_pathlen(x.get());
    if (pl >= 0) bc["path_len_constraint"] = pl;
    j["basic_constraints"] = bc;
  }

  // ---- Subject Alternative Names ----
  {
    json sans = json::array();
    int crit = -1;
    GENERAL_NAMES* g = static_cast<GENERAL_NAMES*>(X509_get_ext_d2i(x.get(), NID_subject_alt_name, &crit, nullptr));
    for (int i = 0; g && i < sk_GENERAL_NAME_num(g); ++i) {
      const GENERAL_NAME* gn = sk_GENERAL_NAME_value(g, i);
      auto str_entry = [&](const char* type, const ASN1_STRING* s) {
        const char* d = reinterpret_cast<const char*>(ASN1_STRING_get0_data(s));
        size_t n = static_cast<size_t>(ASN1_STRING_length(s));
        if (std::memchr(d, 0, n)) warnings.push_back("SAN contains embedded NUL byte (spoofing attempt)");
        sans.push_back({{"type", type}, {"value", sanitize(d, n)}});
      };
      switch (gn->type) {
        case GEN_DNS: str_entry("DNS", gn->d.dNSName); break;
        case GEN_EMAIL: str_entry("email", gn->d.rfc822Name); break;
        case GEN_URI: str_entry("URI", gn->d.uniformResourceIdentifier); break;
        case GEN_IPADD: {
          const ASN1_OCTET_STRING* ip = gn->d.iPAddress;
          sans.push_back({{"type", "IP"},
                          {"value", ip_to_string(ASN1_STRING_get0_data(ip), ASN1_STRING_length(ip))}});
          break;
        }
        case GEN_DIRNAME: sans.push_back({{"type", "dirName"}, {"value", name_to_string(gn->d.directoryName)}}); break;
        default: sans.push_back({{"type", "other"}, {"value", "type-" + std::to_string(gn->type)}}); break;
      }
    }
    if (g) GENERAL_NAMES_free(g);
    j["subject_alt_names"] = sans;
  }

  // ---- Signature verification ----
  bool self_signed = X509_self_signed(x.get(), 0) == 1;
  ERR_clear_error();
  j["self_signed"] = self_signed;
  std::string status;
  bool ok = false;
  auto verify_with = [&](X509* issuer_cert) -> bool {
    EVP_PKEY* ik = X509_get0_pubkey(issuer_cert);
    int r = ik ? X509_verify(x.get(), ik) : -1;
    ERR_clear_error();
    return r == 1;
  };

  if (issuer_data) {
    std::string ifmt;
    bool dummy = true;
    X509Ptr issuer = load_cert(*issuer_data, ifmt, dummy);
    j["issuer_certificate"] = {{"subject", name_to_string(X509_get_subject_name(issuer.get()))},
                               {"format", ifmt},
                               {"is_ca", X509_check_ca(issuer.get()) > 0}};
    int rel = X509_check_issued(issuer.get(), x.get());
    checks["issuer_relationship"] = (rel == X509_V_OK);
    if (rel != X509_V_OK)
      errors.push_back(std::string("supplied issuer does not match certificate: ") + X509_verify_cert_error_string(rel));
    bool sig_ok = verify_with(issuer.get());
    checks["signature_valid"] = sig_ok;
    if (!sig_ok) errors.push_back("signature verification FAILED with supplied issuer public key");
    if (errors.empty()) { status = "VERIFIED_WITH_ISSUER"; ok = true; }
  } else if (self_signed) {
    bool sig_ok = verify_with(x.get());
    checks["signature_valid"] = sig_ok;
    if (!sig_ok) errors.push_back("self-signature verification FAILED");
    else warnings.push_back("self-signed: signature is internally consistent but there is no external trust anchor");
    if (errors.empty()) { status = "SELF_SIGNED_VALID"; ok = true; }
  } else {
    checks["signature_valid"] = nullptr;
    warnings.push_back("issuer key not supplied: only structure/algorithm consistency was checked; NOT trusted");
    if (errors.empty()) status = "UNVERIFIED_NO_ISSUER";
  }
  if (!errors.empty()) { status = "FAILED"; ok = false; }

  j["checks"] = checks;
  j["errors"] = errors;
  j["warnings"] = warnings;
  j["status"] = status;
  j["trusted_signature"] = ok;
  return CertReport{j, status, ok};
}

CertReport analyze_certificate_files(const std::string& cert_path, const std::string& issuer_path,
                                     const CertOptions& opt) {
  Bytes c = read_file(cert_path, 1 << 20);
  if (issuer_path.empty()) return analyze_certificate(c, nullptr, opt);
  Bytes i = read_file(issuer_path, 1 << 20);
  return analyze_certificate(c, &i, opt);
}

}  // namespace lab4
