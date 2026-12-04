#!/usr/bin/env bash
# Build and test Lab 3 on Ubuntu. Usage: scripts/build_linux.sh [gcc|clang]
set -euo pipefail
cd "$(dirname "$0")/.."

COMPILER="${1:-gcc}"
case "$COMPILER" in
    gcc)
        BUILD_DIR="${BUILD_DIR:-build_ubuntu_gcc}"
        CMAKE_ARGS=()
        command -v g++ >/dev/null || { echo "ERROR: g++ not found in PATH" >&2; exit 1; }
        ;;
    clang)
        BUILD_DIR="${BUILD_DIR:-build_ubuntu_clang}"
        CMAKE_ARGS=(-DCMAKE_CXX_COMPILER=clang++)
        command -v clang++ >/dev/null || { echo "ERROR: clang++ not found in PATH" >&2; exit 1; }
        ;;
    *)
        echo "Usage: scripts/build_linux.sh [gcc|clang]" >&2
        exit 2
        ;;
esac

command -v cmake >/dev/null || { echo "ERROR: cmake not found in PATH" >&2; exit 1; }
echo "Building Lab 3 with $COMPILER in $BUILD_DIR"
cmake -S . -B "$BUILD_DIR" "${CMAKE_ARGS[@]}" -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD_DIR" --parallel
ctest --test-dir "$BUILD_DIR" --output-on-failure
