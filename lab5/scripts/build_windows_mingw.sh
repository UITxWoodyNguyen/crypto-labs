#!/usr/bin/env bash
# Windows (MinGW-w64) MSYS2 helper. Builds into build_windows_gcc/ using prebuilt D:/UIT/NT219/libs or MSYS2 libs.
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ "${1:-}" == "--install-deps" ]]; then
  pacman -S --needed --noconfirm mingw-w64-x86_64-toolchain mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja \
    mingw-w64-x86_64-openssl mingw-w64-x86_64-crypto++ mingw-w64-x86_64-nlohmann-json mingw-w64-x86_64-catch git
fi
BUILD_DIR="build_windows_gcc"
cmake -S . -B "$BUILD_DIR" -G "MinGW Makefiles" -DCMAKE_CXX_COMPILER=g++.exe -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD_DIR" --parallel
ctest --test-dir "$BUILD_DIR" --output-on-failure
echo "OK -> $(pwd)/$BUILD_DIR/sigtool.exe and sigbench.exe"
