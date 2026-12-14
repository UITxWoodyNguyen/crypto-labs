#!/usr/bin/env bash
# Windows (MinGW-w64) from an MSYS2 "MINGW64" shell. MSYS2's openssl package is >= 3.5 (check: openssl version).
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ "${1:-}" == "--install-deps" ]]; then
  pacman -S --needed --noconfirm mingw-w64-x86_64-toolchain mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja \
    mingw-w64-x86_64-openssl mingw-w64-x86_64-nlohmann-json mingw-w64-x86_64-catch git
fi
mkdir -p build && cd build
cmake .. -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build .
ctest --output-on-failure
echo "OK -> $(pwd)/pqtool.exe and pqbench.exe"
