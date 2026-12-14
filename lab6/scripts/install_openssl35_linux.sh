#!/usr/bin/env bash
# Builds OpenSSL 3.5.x (first release with ML-KEM / ML-DSA) into $PREFIX (default ~/openssl-3.5) for Ubuntu 22.04/24.04.
# Ubuntu 26.04+, Fedora 42+, Debian 13 already ship >= 3.5 (then you do not need this script).
set -euo pipefail
VERSION="${OPENSSL_VERSION:-3.5.0}"
PREFIX="${PREFIX:-$HOME/openssl-3.5}"
sudo apt-get update && sudo apt-get install -y build-essential perl wget ca-certificates
cd "$(mktemp -d)"
wget -q "https://github.com/openssl/openssl/releases/download/openssl-${VERSION}/openssl-${VERSION}.tar.gz"
tar xf "openssl-${VERSION}.tar.gz" && cd "openssl-${VERSION}"
./Configure --prefix="$PREFIX" --libdir=lib no-docs
make -j"$(nproc)" && make install_sw
echo
echo "Installed to $PREFIX. Configure Lab 6 with:"
echo "  cmake .. -DOPENSSL_ROOT_DIR=$PREFIX -DCMAKE_BUILD_RPATH=$PREFIX/lib -DCMAKE_INSTALL_RPATH=$PREFIX/lib"
