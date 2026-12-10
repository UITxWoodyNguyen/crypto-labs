#!/usr/bin/env bash
# build_linux.sh - Build & test Lab 5 (sigtool, sigbench) on Ubuntu Linux.
# Usage (from lab5/):
#     scripts/build_linux.sh [gcc|clang] [--clean] [--install-deps]
set -euo pipefail

LAB_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$LAB_DIR"

COMPILER="gcc"
CLEAN=0
INSTALL=0

for arg in "$@"; do
  case "$arg" in
    gcc|clang) COMPILER="$arg" ;;
    --clean) CLEAN=1 ;;
    --install-deps) INSTALL=1 ;;
    -h|--help)
      sed -n '2,5p' "$0"
      exit 0
      ;;
    *) echo "[ERROR] Unknown argument: $arg" >&2; exit 1 ;;
  esac
done

if [[ $INSTALL -eq 1 ]]; then
  echo "[INFO] Installing Ubuntu build dependencies..."
  sudo apt-get update
  sudo apt-get install -y build-essential cmake git pkg-config libssl-dev libcrypto++-dev nlohmann-json3-dev catch2
fi

command -v cmake >/dev/null || { echo "[ERROR] cmake not found" >&2; exit 1; }

case "$COMPILER" in
  gcc)
    BUILD_DIR="build_ubuntu_gcc"
    CMAKE_ARGS=()
    command -v g++ >/dev/null || { echo "[ERROR] g++ not found" >&2; exit 1; }
    ;;
  clang)
    BUILD_DIR="build_ubuntu_clang"
    CMAKE_ARGS=(-DCMAKE_CXX_COMPILER=clang++)
    command -v clang++ >/dev/null || { echo "[ERROR] clang++ not found" >&2; exit 1; }
    ;;
esac

[[ $CLEAN -eq 1 ]] && rm -rf "$BUILD_DIR"

CRYPTOPP_ROOT="${CRYPTOPP_ROOT_DIR:-$HOME/Desktop/nt219lib/cryptopp}"
OPENSSL_ROOT="${OPENSSL_ROOT_DIR:-$HOME/Desktop/nt219lib/openssl/$COMPILER}"
EXTRA_CMAKE=()
if [[ -d "$CRYPTOPP_ROOT" ]]; then
  EXTRA_CMAKE+=(-DCRYPTOPP_ROOT_DIR="$CRYPTOPP_ROOT")
fi
if [[ -d "$OPENSSL_ROOT" ]]; then
  EXTRA_CMAKE+=(-DOPENSSL_ROOT_DIR="$OPENSSL_ROOT")
fi

echo "=== Building Lab 5 ($COMPILER) -> $BUILD_DIR ==="
cmake -S . -B "$BUILD_DIR" "${CMAKE_ARGS[@]}" "${EXTRA_CMAKE[@]}" -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD_DIR" --parallel
ctest --test-dir "$BUILD_DIR" --output-on-failure

echo "SUCCESS -> $LAB_DIR/$BUILD_DIR/sigtool and $LAB_DIR/$BUILD_DIR/sigbench"
