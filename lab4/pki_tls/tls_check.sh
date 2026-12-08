#!/usr/bin/env bash
# Collects the TLS evidence required by the lab: negotiated protocol/cipher, chain + hostname
# verification, and NEGATIVE checks (legacy protocol / weak suite must be refused).
# usage: tls_check.sh [host] [port] [ca.crt] [outfile]
set -uo pipefail
HOST=${1:-localhost}; PORT=${2:-443}
CA=${3:-$(dirname "$0")/out/ca.crt}
OUTF=${4:-Output/ubuntu/test_results/tls_verification.log}
mkdir -p "$(dirname "$OUTF")"
sc() { openssl s_client -connect "$HOST:$PORT" -servername "$HOST" "$@" </dev/null 2>&1; }
{
  echo "=== $(date -u +%FT%TZ)  target $HOST:$PORT  ($(openssl version)) ==="
  echo; echo "--- [1] TLS 1.3: chain + hostname verification ---"
  sc -CAfile "$CA" -tls1_3 -verify_hostname "$HOST" -verify_return_error -showcerts \
     | grep -E "^ *[0-9]+ s:|^ +i:|a:PKEY|Protocol|Cipher|Peer sig|Server Temp|Verification|Verified peername|Verify return"
  echo; echo "--- [2] TLS 1.2 ---"
  sc -CAfile "$CA" -tls1_2 -verify_return_error | grep -E "Protocol|Cipher is|Peer sig|Server Temp|Verification|Verify return"
  echo; echo "--- [3] NEGATIVE: TLS 1.1 must be refused ---"
  sc -tls1_1 -cipher "ALL:@SECLEVEL=0" | grep -iE "alert|error|no protocols|wrong version|unsupported" | head -2 || true
  echo; echo "--- [4] NEGATIVE: TLS 1.0 must be refused ---"
  sc -tls1 -cipher "ALL:@SECLEVEL=0" | grep -iE "alert|error|no protocols|wrong version|unsupported" | head -2 || true
  echo; echo "--- [5] NEGATIVE: RSA-kex / CBC suite must be refused ---"
  sc -tls1_2 -cipher "AES128-SHA:@SECLEVEL=0" | grep -iE "alert|handshake failure|no cipher" | head -2 || true
  echo; echo "--- [6] NEGATIVE: untrusted CA must fail verification ---"
  sc -verify_return_error -no-CAfile -no-CApath | grep -iE "verify error|Verification error|Verify return code: [1-9]" | head -2 || true
  echo; echo "--- [7] Certificate parsed by our own tool ---"
  if [[ -x build/hashtool ]]; then
    sc -showcerts | sed -n '/BEGIN CERTIFICATE/,/END CERTIFICATE/{p;/END CERTIFICATE/q}' > /tmp/_served_leaf.pem
    build/hashtool cert-verify --cert /tmp/_served_leaf.pem --issuer "$CA" 2>&1 | grep -E '"(subject|issuer|status|name)"|RESULT'
  fi
} | tee "$OUTF"
