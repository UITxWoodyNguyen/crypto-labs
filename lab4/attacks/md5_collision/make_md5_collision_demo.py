#!/usr/bin/env python3
"""
Lab 4, Section 4 - Controlled MD5 collision demo (Option B: two C++ programs, same MD5).

DEFENSIVE EDUCATION ONLY - offline sandbox, benign payloads, no real-world targets.

This script does NOT implement a collision attack. It drives an existing, published tool
(`md5_fastcoll` from Marc Stevens' hashclash project, or the original `fastcoll`) and then:

  1. builds an identical C++ prefix (ending inside an open /* comment) padded to 64 bytes,
  2. asks fastcoll for two 128-byte collision blocks that differ but make MD5 collide,
  3. appends an IDENTICAL suffix to both files (this is why Merkle-Damgard collisions are
     "extendable": equal internal state + equal suffix => equal final digest),
  4. proves MD5(A) == MD5(B) while SHA-256(A) != SHA-256(B),
  5. compiles and runs both programs: each reads its own source and branches on one of the
     bytes that differ -> two files with the same MD5 behave differently.

Usage:
  python3 make_md5_collision_demo.py --fastcoll /path/to/md5_fastcoll \
          --out-dir ../../Output/ubuntu/attacks/md5_collision [--hashtool ../../build/hashtool] [--no-compile]

Getting the tool (verify against the hashclash README for your platform):
  git clone https://github.com/cr-marcstevens/hashclash && cd hashclash && ./build.sh   # -> bin/md5_fastcoll
  (CLI used here: md5_fastcoll -p PREFIX_FILE -o OUT1 OUT2)
"""
import argparse
import hashlib
import platform
import shutil
import subprocess
import sys
import time
from pathlib import Path

PREAMBLE = (
    "// Lab 4 - controlled MD5 collision demo (program body is in the suffix).\n"
    "#include <cstdio>\n#include <fstream>\n#include <iterator>\n#include <vector>\n"
    "/* collision-block zone: bytes below differ between A and B and are ignored by the compiler "
)


def build_prefix() -> bytes:
    raw = PREAMBLE.encode()
    pad = (-len(raw)) % 64
    return raw + b" " * pad  # fastcoll needs no zero padding if we are already 64-aligned


def run_fastcoll(tool: str, prefix_path: Path, o1: Path, o2: Path) -> float:
    t0 = time.time()
    subprocess.run([tool, "-p", str(prefix_path), "-o", str(o1), str(o2)],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return time.time() - t0


def md5(b: bytes) -> str:
    return hashlib.md5(b).hexdigest()


def sha256(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--fastcoll", default=shutil.which("md5_fastcoll") or shutil.which("fastcoll"),
                    help="path to md5_fastcoll / fastcoll (hashclash)")
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--hashtool", help="path to ./build/hashtool to cross-check digests with our own tool")
    ap.add_argument("--no-compile", action="store_true")
    ap.add_argument("--max-tries", type=int, default=20)
    a = ap.parse_args()
    if not a.fastcoll:
        print("error: md5_fastcoll/fastcoll not found; pass --fastcoll PATH (see header for how to build it)", file=sys.stderr)
        return 1
    out = Path(a.out_dir)
    out.mkdir(parents=True, exist_ok=True)

    prefix = build_prefix()
    assert len(prefix) % 64 == 0
    (out / "prefix.bin").write_bytes(prefix)

    # fastcoll output = prefix || 128 bytes of collision blocks (for 64-aligned prefix)
    for attempt in range(1, a.max_tries + 1):
        secs = run_fastcoll(a.fastcoll, out / "prefix.bin", out / "raw1.bin", out / "raw2.bin")
        r1, r2 = (out / "raw1.bin").read_bytes(), (out / "raw2.bin").read_bytes()
        if not (r1.startswith(prefix) and r2.startswith(prefix) and len(r1) == len(r2) == len(prefix) + 128):
            print("unexpected fastcoll output layout", file=sys.stderr)
            return 2
        b1, b2 = r1[len(prefix):], r2[len(prefix):]
        # The blocks live inside a C comment: they must not contain the terminator "*/".
        if b"*/" not in b1 and b"*/" not in b2 and md5(r1) == md5(r2) and r1 != r2:
            break
    else:
        print("could not obtain collision blocks free of '*/' (retry)", file=sys.stderr)
        return 2

    diff_idx = [i for i in range(len(r1)) if r1[i] != r2[i]]
    off = diff_idx[0]
    marker = r1[off]
    suffix = (
        "\n*/\n"
        "// ---- identical suffix (same bytes in A and B) ----\n"
        "int main(int argc, char** argv) {\n"
        "  std::ifstream f(argc > 1 ? argv[1] : __FILE__, std::ios::binary);\n"
        "  std::vector<char> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());\n"
        f"  const unsigned long OFF = {off}UL;  // first byte where the collision blocks differ\n"
        "  if (d.size() <= OFF) { std::puts(\"cannot read own source: pass it as argv[1]\"); return 2; }\n"
        f"  if (static_cast<unsigned char>(d[OFF]) == 0x{marker:02x})\n"
        "    std::puts(\"Program A: benign behaviour\");\n"
        "  else\n"
        "    std::puts(\"Program B: DIFFERENT behaviour (same MD5 as A)\");\n"
        "  return 0;\n}\n"
    ).encode()
    fa, fb = r1 + suffix, r2 + suffix
    (out / "collision_A.cpp").write_bytes(fa)
    (out / "collision_B.cpp").write_bytes(fb)
    for n in ("raw1.bin", "raw2.bin"):
        (out / n).unlink()

    ma, mb, sa, sb = md5(fa), md5(fb), sha256(fa), sha256(fb)
    ok = ma == mb and sa != sb and fa != fb
    lines = [
        "=== Lab 4 - MD5 collision demo (Option B: two C++ programs) ===",
        f"platform            : {platform.platform()}",
        f"fastcoll            : {a.fastcoll}  (generation time {secs:.2f}s, attempts {attempt})",
        f"file size           : {len(fa)} bytes each (prefix {len(prefix)} + 128 collision bytes + suffix {len(suffix)})",
        f"differing bytes     : {len(diff_idx)} (first at offset {off})",
        f"MD5(collision_A.cpp): {ma}",
        f"MD5(collision_B.cpp): {mb}",
        f"SHA-256(A)          : {sa}",
        f"SHA-256(B)          : {sb}",
        f"RESULT              : {'COLLISION CONFIRMED (MD5 equal, SHA-256 different)' if ok else 'FAILED'}",
    ]
    if a.hashtool:
        for n in ("collision_A.cpp", "collision_B.cpp"):
            r = subprocess.run([a.hashtool, "hash", "--algo", "md5", "--allow-legacy", "--in", str(out / n)],
                               capture_output=True, text=True)
            lines.append(f"hashtool md5 {n}: {r.stdout.strip()}")
            r = subprocess.run([a.hashtool, "hash", "--algo", "sha256", "--in", str(out / n)],
                               capture_output=True, text=True)
            lines.append(f"hashtool sha256 {n}: {r.stdout.strip()}")
    if not a.no_compile and ok:
        cxx = shutil.which("g++") or shutil.which("clang++") or shutil.which("c++")
        if cxx:
            for tag in ("A", "B"):
                src = out / f"collision_{tag}.cpp"
                exe = out / (f"collision_{tag}" + (".exe" if platform.system() == "Windows" else ""))
                c = subprocess.run([cxx, "-std=c++17", "-w", str(src), "-o", str(exe)], capture_output=True, text=True)
                if c.returncode != 0:
                    lines.append(f"compile {tag}: FAILED ({c.stderr.strip()[:200]})")
                    continue
                r = subprocess.run([str(exe), str(src)], capture_output=True, text=True)
                lines.append(f"run collision_{tag}: {r.stdout.strip()}")
        else:
            lines.append("compile: no C++ compiler found (skipped)")
    lines += [
        "",
        "Why this works: MD5 is Merkle-Damgard. fastcoll finds two blocks that bring the internal state to the",
        "same value from the same prefix; any identical suffix then preserves the collision.",
        "This is a COLLISION (two inputs, attacker chooses prefix) - NOT a preimage attack: given a fixed",
        "digest, finding a matching input is still ~2^128 work for MD5.",
    ]
    (out / "md5_collision_report.txt").write_text("\n".join(lines) + "\n")
    print("\n".join(lines))
    return 0 if ok else 3


if __name__ == "__main__":
    sys.exit(main())
