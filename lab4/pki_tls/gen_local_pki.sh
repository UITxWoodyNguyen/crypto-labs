#!/usr/bin/env bash
# Generates an OFFLINE lab PKI: ECDSA P-256 root CA + ECDSA P-256 server certificate (SAN: localhost).
# Use this when a public CA (ZeroSSL/Let's Encrypt) is unavailable for the TLS deployment task.
# Output: pki_tls/out/{ca.key,ca.crt,server.key,server.crt,fullchain.pem}   (TEST KEYS ONLY)
set -euo pipefail
cd "$(dirname "$0")"
OUT=out; mkdir -p "$OUT"; umask 077

# --- Root CA (self-signed, ECDSA P-256, SHA-256) ---
openssl ecparam -name prime256v1 -genkey -noout -out $OUT/ca.key
openssl req -x509 -new -key $OUT/ca.key -sha256 -days 825 -out $OUT/ca.crt \
  -subj "/C=VN/O=Lab4 Crypto Course/CN=Lab4 Test Root CA" \
  -addext "basicConstraints=critical,CA:TRUE,pathlen:0" \
  -addext "keyUsage=critical,keyCertSign,cRLSign" \
  -addext "subjectKeyIdentifier=hash"

# --- Server certificate (ECDSA P-256) signed by the CA ---
openssl ecparam -name prime256v1 -genkey -noout -out $OUT/server.key
openssl req -new -key $OUT/server.key -out $OUT/server.csr -subj "/C=VN/O=Lab4 Crypto Course/CN=localhost"
cat > $OUT/server.ext <<EXT
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=serverAuth
subjectAltName=DNS:localhost,IP:127.0.0.1,IP:::1
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid:always
EXT
openssl x509 -req -in $OUT/server.csr -CA $OUT/ca.crt -CAkey $OUT/ca.key -CAcreateserial \
  -out $OUT/server.crt -days 90 -sha256 -extfile $OUT/server.ext
cat $OUT/server.crt $OUT/ca.crt > $OUT/fullchain.pem
rm -f $OUT/server.csr $OUT/server.ext $OUT/ca.srl
echo "Done. Verify with:  hashtool cert-verify --cert $OUT/server.crt --issuer $OUT/ca.crt"
