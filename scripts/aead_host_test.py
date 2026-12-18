"""Builds and runs src/carplay/test_aead_host.c (nbt_carplay's ChaCha20-Poly1305: exact, and how fast) on a PC.

SPDX-License-Identifier: GPL-3.0-only

Takes Mbed TLS 3.6.7 as build_all.py does (local/mbedtls-3.6.7.tar.bz2, SHA-256 checked, QNX configuration) and
Monocypher 4.0.2 as carplay_deps.py does (local/monocypher-4.0.2, commit checked), builds Mbed TLS's crypto library
with the given compiler into build/aead-host/<name>/ (once; kept), then the test, and runs it.

  python3 scripts/aead_host_test.py                                    (cc, here)
  python3 scripts/aead_host_test.py --name x86_64 --cc "clang -arch x86_64" --run "arch -x86_64"   (macOS, Rosetta)
  python3 scripts/aead_host_test.py --name i686 --cc i686-w64-mingw32-gcc \
      --cflags "-march=i686 -mincoming-stack-boundary=4" --run wine    (32-bit x86, a compiler counting on a 16-byte
                                                                        stack as QNX's does, on a 4-byte one)
  ... -- quick | bench                                                 (the test's argument)
  ... --cflags=-Werror                                                 (one option alone: with "=", else argparse
                                                                        takes it for one of its own)

  python3 scripts/aead_host_test.py --stack-i386     (x86 Linux, WSL too, no 32-bit libraries needed: builds and runs
      src/carplay/test_simd_stack_i386.c, the SSE2 kernels with the stack 4, 8, 12 bytes past 16 on a real CPU, and its
      control without the kernels' own stack alignment, which must die of SIGSEGV; exit 0 = both as they must be)
"""
import argparse
import concurrent.futures
import os
import shlex
import signal
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_all  # noqa: E402  (add_mbedtls, Stage: the same Mbed TLS as the car's build)
import carplay_deps  # noqa: E402
import mbedtls_fast_primes  # noqa: E402  (its copies of two library files, for nbt_keygen: not built here)

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "aead-host"


def sources():
    """Mbed TLS (staged once into build/aead-host/src) and Monocypher (local/)."""
    src = OUT / "src"
    top = src / ("mbedtls-" + build_all.MBEDTLS_VERSION)
    if not (top / "library" / "chachapoly.c").exists():
        build_all.add_mbedtls(build_all.Stage(src))
    name, tag, commit, url, _ = next(d for d in carplay_deps.DEPS if d[0] == "monocypher")
    mono = carplay_deps.checkout(name, tag, commit, url)
    return top, mono


def build(name, cc, cflags, ar):
    top, mono = sources()
    folder = OUT / name
    objects = folder / "mbedtls-obj"
    objects.mkdir(parents=True, exist_ok=True)
    base = [*cc, "-std=gnu99", "-O2", *cflags]
    jobs = []
    for c in sorted((top / "library").glob("*.c")):
        if c.name in mbedtls_fast_primes.NAMES.values():
            continue
        o = objects / (c.stem + ".o")
        if not o.exists():
            jobs.append([*base, "-w", "-I" + str(top / "include"), "-I" + str(top / "library"), "-c", str(c),
                         "-o", str(o)])
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        for result in pool.map(lambda cmd: subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT),
                                jobs):
            if result.returncode:
                raise SystemExit(result.stdout.decode(errors="replace"))
    lib = folder / "libmbedcrypto.a"
    if jobs or not lib.exists():
        if lib.exists():
            lib.unlink()
        made = subprocess.run([*ar, "rcs", str(lib), *sorted(str(o) for o in objects.glob("*.o"))],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT)   # (macOS: "has no symbols" notes)
        if made.returncode:
            raise SystemExit(made.stdout.decode(errors="replace"))
    exe = folder / ("test_aead_host" + (".exe" if "mingw" in " ".join(cc) else ""))
    cmd = [*base, "-Wall", "-Wextra", "-I" + str(ROOT / "src/carplay"), "-I" + str(top / "include"),
           "-I" + str(mono / "src"), "-I" + str(mono / "src/optional"), str(ROOT / "src/carplay/test_aead_host.c"),
           str(mono / "src/monocypher.c"), str(mono / "src/optional/monocypher-ed25519.c"), str(lib), "-o", str(exe)]
    cmd.append("-lbcrypt" if "mingw" in " ".join(cc) else "-lm")   # (Windows: Mbed TLS's entropy source)
    subprocess.run(cmd, check=True)
    return exe


STRING_H = """/* test_simd_stack_i386.c defines these itself (freestanding: no C library) */
#ifndef TEST_SIMD_STACK_STRING_H
#define TEST_SIMD_STACK_STRING_H
#include <stddef.h>
void* memcpy(void* d, const void* s, size_t n);
void* memset(void* d, int c, size_t n);
int memcmp(const void* a, const void* b, size_t n);
#endif
"""


def stack_i386(cc, cflags, run):
    """test_simd_stack_i386.c and its control (no stack alignment in the kernels: must fault). 0 = both right."""
    folder = OUT / "stack-i386"
    (folder / "include").mkdir(parents=True, exist_ok=True)
    (folder / "include" / "string.h").write_text(STRING_H)
    base = [*cc, "-m32", "-O2", "-march=i686", "-std=gnu99", "-Wall", "-Wextra", "-ffreestanding", "-nostdlib",
            "-static", "-fno-pic", "-no-pie", "-fno-stack-protector", "-fno-tree-loop-distribute-patterns", *cflags,
            "-I" + str(folder / "include"), "-I" + str(ROOT / "src/carplay"),
            str(ROOT / "src/carplay/test_simd_stack_i386.c")]
    test, control = folder / "test_simd_stack_i386", folder / "test_simd_stack_i386_control"
    subprocess.run([*base, "-o", str(test)], check=True)
    subprocess.run([*base, "-DCP_SIMD_ALIGN_STACK=", "-o", str(control)], check=True)
    print("built", test, flush=True)
    result = subprocess.run([*run, str(test)]).returncode
    print("control, the kernels without force_align_arg_pointer (must die of SIGSEGV at +04):", flush=True)
    crashed = subprocess.run([*run, str(control)]).returncode
    if crashed in (-signal.SIGSEGV, 128 + signal.SIGSEGV):
        print("\ncontrol: SIGSEGV, as it must be: this CPU faults on a misaligned movdqa, so the run above means it")
        return result
    print("\ncontrol: exit %d, no fault: this CPU (or emulator) does not fault on a misaligned movdqa, so the run above "
          "says nothing about the stack" % crashed)
    return result or 1


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--name", default="host", help="build/aead-host/<name> (one per compiler and flags)")
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"), help="the compiler, with its own options")
    parser.add_argument("--cflags", default="", help="more options, for Mbed TLS and the test alike")
    parser.add_argument("--ar", help="the archiver (default: the compiler's own, else ar)")
    parser.add_argument("--run", default="", help="a command to run the test with (wine, arch -x86_64, ...)")
    parser.add_argument("--no-run", action="store_true", help="only build")
    parser.add_argument("--stack-i386", action="store_true",
                        help="instead: test_simd_stack_i386.c and its control (32-bit, freestanding; x86 Linux)")
    parser.add_argument("args", nargs="*", help="for the test: quick or bench")
    args = parser.parse_args()
    cc = shlex.split(args.cc)
    ar = shlex.split(args.ar) if args.ar else None
    if not ar:
        guess = cc[0][:-3] + "ar" if cc[0].endswith("gcc") else "ar"
        ar = [guess]
    if args.stack_i386:
        return stack_i386(cc, shlex.split(args.cflags), shlex.split(args.run))
    exe = build(args.name, cc, shlex.split(args.cflags), ar)
    print("built", exe, flush=True)
    if args.no_run:
        return 0
    return subprocess.run([*shlex.split(args.run), str(exe), *args.args]).returncode


if __name__ == "__main__":
    raise SystemExit(main())
