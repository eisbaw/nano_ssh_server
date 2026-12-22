#!/usr/bin/env bash
# test_cross.sh - run v37-stream's core on processors that differ from
# x86-64 in byte order and word size, as v33-portable/test_cross.sh does
# for v33: the test build of the core (test_main.c) is cross-compiled and
# run under qemu's user-mode emulation through all the checks of
# tests/test_portable.py, and the server (nanossh.c + v35's net_posix.c)
# is cross-compiled, started under qemu and logged into with the real
# OpenSSH client - once with the right password, once with a wrong one.
#
#   s390x   64-bit, big-endian        arm    32-bit, little-endian
#   ppc64   64-bit, big-endian        i686   32-bit, little-endian
#
# Used by `just test-stream-cross`.  The compilers and qemu come from
# v33-portable/cross.nix (same nixpkgs as shell.nix; about 500 MB on first
# use).  CROSS=path takes them from PATH instead, with the Debian/Ubuntu
# names (gcc-s390x-linux-gnu, gcc-powerpc64-linux-gnu,
# gcc-arm-linux-gnueabihf, gcc-i686-linux-gnu, qemu-user), linked statically.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
iters=${ITERS:-40}
port=${PORT:-2222}
work=$(mktemp -d)
server=
trap '[ -n "$server" ] && kill "$server" 2>/dev/null; rm -r "$work"' EXIT

tool() {        # tool <attribute>: the store path of one cross.nix entry
    nix-build "$root/v33-portable/cross.nix" -A "$1" --no-out-link
}

login() {       # login <password>: what the OpenSSH client prints
    sshpass -p "$1" ssh -o StrictHostKeyChecking=no \
        -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR \
        -o PreferredAuthentications=password -o PubkeyAuthentication=no \
        -o NumberOfPasswordPrompts=1 -o ConnectTimeout=120 \
        -p "$port" user@localhost 2>&1 || true
}

if [ "${CROSS:-nix}" = path ]; then
    targets=("s390x s390x-linux-gnu-gcc qemu-s390x"
             "ppc64 powerpc64-linux-gnu-gcc qemu-ppc64"
             "arm arm-linux-gnueabihf-gcc qemu-arm"
             "i686 i686-linux-gnu-gcc qemu-i386")
    static=-static
else
    qemu=$(tool qemu)
    targets=("s390x s390x-unknown-linux-gnu-gcc qemu-s390x"
             "ppc64 powerpc64-unknown-linux-gnuabielfv2-gcc qemu-ppc64"
             "arm armv7l-unknown-linux-gnueabihf-gcc qemu-arm"
             "i686 gcc qemu-i386")
    static=
fi

fail=0
for target in "${targets[@]}"; do
    set -- $target
    name=$1
    if [ -n "$static" ]; then
        cc=$2
        run=$3
    else
        cc=$(tool "$name")/bin/$2
        run=$qemu/bin/$3
    fi

    python3 "$root/tests/test_portable.py" --version v37-stream \
        --cc "$cc" --cflags "-O2 $static" --run "$run" \
        --label "$name under qemu" --iters "$iters" || fail=1

    "$cc" -std=c99 -pedantic -Wall -Wextra -Werror -O2 $static \
        -D_POSIX_C_SOURCE=200809L -DPORT="$port" \
        "$here/nanossh.c" "$root/v35-slim/net_posix.c" -o "$work/server-$name"
    "$run" "$work/server-$name" &
    server=$!
    out=
    for try in 1 2 3 4 5 6; do          # the emulated start-up takes a while
        sleep 2
        out=$(login password123)
        case $out in *"Hello World"*) break ;; esac
    done
    bad=$(login wrong-password)
    kill "$server" 2>/dev/null || true
    wait "$server" 2>/dev/null || true
    server=
    case $out in
    *"Hello World"*) ;;
    *) echo "v37-stream ($name under qemu): FAIL - login: $out"; fail=1; continue ;;
    esac
    case $bad in
    *"Hello World"*) echo "v37-stream ($name under qemu): FAIL - wrong password accepted"; fail=1 ;;
    *) echo "v37-stream ($name under qemu): PASS - OpenSSH login printed Hello World, wrong password refused" ;;
    esac
done
exit $fail
