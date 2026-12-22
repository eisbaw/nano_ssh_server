#!/usr/bin/env python3
"""Differential test of the portable cores against independent references.

Each version’s test_main.c includes the core (nanossh.c) and answers the
requests that v32-asm's test build answers, so the checks are those of
tests/test_asm.py - the generated SHA-256 constants, SHA-256, ChaCha20,
Poly1305, the modular arithmetic under all three moduli, P-256 scalar
multiplication, ECDSA, the mpint encoder, the key generator and the packet
layer back to back - plus two that only this version's ChaCha20 allows:
lengths that are not multiples of four, and a starting block of 1.

The point of the version is that the same C runs anywhere, so the test
build is made in several ways and each is put through all of it:

  default           the compiler's defaults, -O2
  --sanitize        -fsanitize=address,undefined (any report is fatal)
  --cc / --cflags   another compiler or mode, e.g. --cc clang, -m32
  --run             a command that runs the binary, e.g. a qemu-user
                    emulator for a cross-compiled big-endian build (see
                    v33-portable/cross.nix and `just test-portable-cross`)
"""

import argparse
import os
from pathlib import Path
import random
import shlex
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_asm
import test_crypto as ref

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "v33-portable"
STRICT = ["-std=c99", "-pedantic", "-Wall", "-Wextra", "-Werror"]


def build(cc, cflags, directory):
    exe = str(Path(directory) / "test_bin")
    subprocess.run(shlex.split(cc) + STRICT + shlex.split(cflags) +
                   [str(SRC / "test_main.c"), "-o", exe] +
                   (["-lm"] if SRC.name in ("v35-slim", "v36-lean") else []), check=True)
    return exe


def extra_chacha(argv, iters):
    """Any length, from block 0 and from block 1."""
    rng = random.Random(0x5eed33)
    t = test_asm.Target(argv)
    t.start()
    cases = 0
    for n in list(range(1, 70)) + [127, 129, 255, 4091] + \
            [rng.randrange(1, 4100) for _ in range(iters // 2)]:
        for cmd, ctr in ((b"C", 0), (b"c", 1)):
            key = rng.randbytes(32)
            seq = rng.choice([0, 3, 255, 256, rng.getrandbits(32)])
            data = rng.randbytes(n)
            guard = rng.randbytes(16)
            out = t.call(cmd + key + struct.pack("<II", seq, n) + data +
                         guard, n + 16)
            assert out[:n] == ref.chacha_ref(key, seq, ctr, data), \
                ("chacha", n, ctr)
            assert out[n:] == guard, ("chacha overrun", n)
            cases += 1
    t.stop()
    return cases


def seal(key, seq, payload, pad=None):
    """A chacha20-poly1305@openssh.com packet built with the references:
    the smallest padding of at least 4 unless pad is given."""
    if pad is None:
        pad = 4 + (-(1 + len(payload) + 4)) % 8
    body = bytes([pad]) + payload + bytes(pad)
    k2, k1 = key[:32], key[32:]
    head = ref.chacha_ref(k1, seq, 0, struct.pack(">I", len(body)))
    body = ref.chacha_ref(k2, seq, 1, body)
    tag = ref.poly_ref(ref.chacha_ref(k2, seq, 0, bytes(32)), head + body)
    return head + body + tag


def check_stream(argv, iters, keep=272, cap=288):
    """v37 keeps the first cap bytes of a received packet and passes the
    rest through Poly1305 a byte at a time.  Payloads up to keep bytes
    are returned whole whatever the padding makes of the packet's length
    (up to 1 + keep + 255 bytes); longer payloads are refused, after the
    whole packet has been read.  A flipped bit anywhere, also behind what
    is kept, must be refused."""
    rng = random.Random(0x5eed37)
    t = test_asm.Target(argv)
    t.start()

    def refused(data):
        t.send(data)
        t.p.stdin.close()   # a length made longer waits for the rest
        try:
            t.recv(1)
            raise AssertionError("packet accepted")
        except (EOFError, BrokenPipeError):
            pass
        t.start()

    cases = 0
    sizes = sorted(set(list(range(1, 40)) + [keep - 1, keep] +
                       [rng.randrange(1, keep + 1) for _ in range(iters // 4)]))
    for n in sizes:
        smallest = 4 + (-(1 + n + 4)) % 8
        pads = {smallest, 255 - (1 + n + 255) % 8}
        # a packet that ends just short of, at and past the kept bytes
        for end in (cap - 8, cap, cap + 8, cap + 16):
            pad = end - 4 - 1 - n
            if 4 <= pad <= 255 and (1 + n + pad) % 8 == 0:
                pads.add(pad)
        pads.add(rng.choice([q for q in range(4, 256) if (1 + n + q) % 8 == 0]))
        for pad in sorted(pads):
            key = rng.randbytes(64)
            seq = rng.choice([3, 4, 255, 256, rng.getrandbits(32)])
            payload = rng.randbytes(n)
            wire = seal(key, seq, payload, pad)
            req = b"R" + key + struct.pack("<I", seq)
            out = t.call(req + wire, 4 + n)
            assert out == struct.pack("<I", n) + payload, \
                ("stream receive", n, pad)
            body = len(wire) - 16
            bits = [rng.randrange(len(wire) * 8),
                    body * 8 + rng.randrange(128)]
            if body > cap:
                bits.append(rng.randrange(cap * 8, body * 8))
            for bit in bits:
                bad = bytearray(wire)
                bad[bit // 8] ^= 1 << (bit % 8)
                refused(req + bytes(bad))
            cases += 1
    # longer payloads are refused, also with a valid tag, at any length
    for n in [keep + 1, keep + 8, 300, 4087, 32768] + \
            [rng.randrange(keep + 1, 35000) for _ in range(4)]:
        key = rng.randbytes(64)
        wire = seal(key, 3, rng.randbytes(n))
        refused(b"R" + key + struct.pack("<I", 3) + wire)
        cases += 1
    t.stop()
    print(f"Streaming receive: PASS - {cases} packets, padding past the kept "
          f"{cap} bytes, longer payloads and tampering refused")


def check_low_ram(argv):
    """Verify the 1400-byte post-KEXINIT cap and full streaming handshake."""
    import test_compact
    test_compact.check(argv, "v36-lean")
    key = bytes(range(64))
    seq = 3

    def call(data):
        return subprocess.run(argv, input=data, stdout=subprocess.PIPE,
                              check=True, timeout=30).stdout

    # A payload of 1395 fits in a 1400-byte encrypted body. The next
    # byte forces another eight-byte block, which the reader must reject.
    for n in (1395, 1396):
        payload = b"x" * n
        req = b"A" + key + struct.pack("<II", seq, n) + payload
        wire = call(req)
        assert test_asm.open_packet(key, seq, wire) == payload
        expected = struct.pack("<I", n) + payload if n == 1395 else b""
        assert call(req + wire) == wire + expected, f"buffer limit at {n}"
    print("Low RAM: PASS - 1400-byte packet accepted, 1408 rejected")


def check(label, cc, cflags, run, iters):
    with tempfile.TemporaryDirectory(prefix="nano-portable-") as directory:
        argv = shlex.split(run) + [build(cc, cflags, directory)]
        line = test_asm.run_checks(f"{SRC.name} ({label})", argv, iters,
                                   272 if SRC.name == "v37-stream" else None)
        more = extra_chacha(argv, iters)
        if SRC.name in ("v34-compact", "v35-slim", "v36-lean", "v37-stream"):
            import test_compact
            test_compact.check(argv, SRC.name)
        print(f"{line}, ChaCha20 any length {more}")
        if SRC.name == "v37-stream":
            check_stream(argv, iters)
        if SRC.name == "v36-lean":
            low = build(cc, cflags + " -DNANOSSH_BUFFERED_MAX=1400", directory)
            check_low_ram(shlex.split(run) + [low])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", default="v33-portable",
                        choices=["v33-portable", "v34-compact", "v35-slim", "v36-lean",
                                 "v37-stream"])
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--cflags", default="-O2")
    parser.add_argument("--run", default="",
                        help="command prefix that runs the test binary")
    parser.add_argument("--label", default=None)
    parser.add_argument("--sanitize", action="store_true",
                        help="build with AddressSanitizer and UBSan")
    parser.add_argument("--iters", type=int, default=100)
    args = parser.parse_args()
    SRC = ROOT / args.version
    cflags = args.cflags
    label = args.label or f"{args.cc} {cflags}"
    if args.sanitize:
        cflags += " -g -fsanitize=address,undefined" \
                  " -fno-sanitize-recover=all"
        label = args.label or f"{args.cc} {args.cflags}, ASan + UBSan"
        os.environ.setdefault("ASAN_OPTIONS", "detect_leaks=1")
    check(label, args.cc, cflags, args.run, args.iters)
