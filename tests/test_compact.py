"""Check packed messages and handshake buffers for v34 through v36."""
import hashlib
import struct
import subprocess

import test_crypto as ref
from test_asm import mpint_ref


def u32(n):
    return struct.pack(">I", n)


def string(b):
    return u32(len(b)) + b


def take(b):
    n = int.from_bytes(b[:4], "big")
    assert len(b) >= 4 + n
    return b[4:4+n], b[4+n:]


def plain(payload, pad):
    return string(bytes([pad]) + payload + bytes(pad))


def payload(wire):
    body, wire = take(wire)
    assert 4 <= body[0] < len(body)
    return body[1:-body[0]], wire


def check(argv, version_name="v34-compact"):
    def call(data):
        return subprocess.run(argv, input=data, capture_output=False,
                              stdout=subprocess.PIPE, check=True, timeout=120).stdout

    version = b"SSH-2.0-NanoSSH"
    host = string(b"ecdsa-sha2-nistp256")
    cipher = string(b"chacha20-poly1305@openssh.com")
    kex = (b"\x14" + bytes(16) + string(b"ecdh-sha2-nistp256") + host +
           cipher * 2 + bytes(8) + string(b"none") * 2 + bytes(13))
    point = string(b"\x04" + bytes(64))
    ks = string(host + string(b"nistp256") + point)
    moduli = b"".join(m.to_bytes(32, "big") for m in (ref.P, ref.N, ref.PP))
    auth = (b"2" + string(b"user") + string(b"ssh-connection") +
            string(b"password") + b"\0" + string(b"password123"))
    # v35 and v36 use the final '3' (0x33) of the password as USERAUTH_FAILURE.
    failure = string(b"password") + b"\0" if version_name in ("v35-slim", "v36-lean", "v37-stream") else b""
    session = (b"\x11\x5b" + bytes(8) + u32(32768) + u32(16384) +
               b"\x16\x5e" + bytes(4) + string(b"Hello World\r\n") +
               b"\x05\x61" + bytes(4))
    expected = (string(version) + b"\r\n" + moduli + auth + failure + session +
                string(kex) + ks + point + ks[:31])
    assert call(b"B") == expected, "packed template"

    # Longest identification and packet, then the largest possible ECDH_INIT
    # padding. The client scalar is one, so the shared point is Q_S.
    ident = b"SSH-2.0-" + b"x" * 245
    qc = b"\x04" + b"".join(v.to_bytes(32, "big") for v in ref.G)
    banner = version + b"\r\n"

    def check_signature(ic, prefix):
        wire = call(prefix + plain(b"\x1e" + string(qc), 255))
        assert wire.startswith(banner)
        server_kex, wire = payload(wire[len(banner):])
        assert server_kex[:1] + bytes(16) + server_kex[17:] == kex
        reply, wire = payload(wire)
        assert not wire and reply[0] == 31
        host_blob, rest = take(reply[1:])
        qs, rest = take(rest)
        sig, rest = take(rest)
        assert not rest and sig.startswith(host)
        hkey = tuple(int.from_bytes(host_blob[i:i+32], "big") for i in (40, 72))
        shared = int.from_bytes(qs[1:33], "big")
        transcript = b"".join(map(string, (ident, version, ic, server_kex,
                                            host_blob, qc, qs))) + mpint_ref(shared)
        digest = hashlib.sha256(transcript).digest()
        z = int.from_bytes(hashlib.sha256(digest).digest(), "big")
        pair, rest = take(sig[len(host):])
        r, pair = take(pair)
        s, pair = take(pair)
        assert not rest and not pair
        r, s = int.from_bytes(r, "big"), int.from_bytes(s, "big")
        w = pow(s, ref.N - 2, ref.N)
        v = ref.padd(ref.pmul(z * w % ref.N, ref.G), ref.pmul(r * w % ref.N, hkey))
        assert v[0] % ref.N == r, f"signature for {len(ic)}-byte KEXINIT"

    ic = kex.ljust(4087, b"\0")
    prefix = b"H" + ident + b"\r\n" + plain(ic, 4)
    check_signature(ic, prefix)

    if version_name in ("v36-lean", "v37-stream"):
        # v36: 280 bytes precede the KEXINIT payload. End one byte before,
        # on and one byte after a 320-byte chunk boundary, with as
        # much padding as fits while keeping the wire length aligned.
        # v37 streams the packet through a 304-byte buffer whose first
        # 288 bytes are kept: end the payload around those boundaries.
        lengths = (359, 360, 361)
        if version_name == "v37-stream":
            lengths += (282, 283, 284, 298, 299, 300, 315, 316, 317)
        for n in lengths:
            data = kex.ljust(n, b"\0")
            pad = 255 - ((5 + n + 255) % 8)
            check_signature(data, b"H" + ident + b"\r\n" + plain(data, pad))

    # An oversized second packet can overwrite the transcript but must
    # end the connection before any of the overwritten data is used.
    wire = call(prefix + plain(b"\x1e" + bytes(4086), 4))
    assert wire.startswith(banner)
    _, rest = payload(wire[len(banner):])
    assert not rest, "unexpected reply to oversized ECDH_INIT"
    print("Packed data: PASS - template, maximum transcript, oversized ECDH_INIT")
