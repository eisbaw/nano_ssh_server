#!/usr/bin/env bash
# mcu_size.sh - what a portable core costs on Cortex-M: flash and static
# RAM of an image linked with the core, minus the same image linked with
# an empty core.  Unlike the object sizes of `make compare`, this counts
# the C library and compiler runtime routines the core pulls in: memcpy
# and memset, and for v35/v36 also setjmp/longjmp, the soft-float double
# routines and sqrt.  newlib-nano, -Os, --gc-sections.
#
#   mcu_size.sh [version ...]        default: v35-slim v36-lean v37-stream
#
# Needs arm-none-eabi-gcc with newlib-nano: the ARM GNU toolchain, or
# `nix-shell v37-stream/mcu.nix`.  CPUS and EXTRA (more compiler options,
# e.g. EXTRA="-mfpu=fpv5-d16 -mfloat-abi=hard -fno-math-errno") select the
# targets.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
cc=${ARM_CC:-arm-none-eabi-gcc}
cpus=${CPUS:-cortex-m0plus cortex-m3 cortex-m4 cortex-m7}
extra=${EXTRA:-}
[ $# -gt 0 ] || set -- v35-slim v36-lean v37-stream
work=$(mktemp -d)
trap 'rm -r "$work"' EXIT

image() {       # image <core.c> <out.elf> <cpu>: flash and RAM of one image
    # shellcheck disable=SC2086
    "$cc" -mcpu="$3" -mthumb -Os -std=c99 -ffunction-sections -fdata-sections \
        $extra -I"$(dirname "$1")" "$here/mcu/app.c" "$here/mcu/plat.c" "$1" \
        --specs=nano.specs --specs=nosys.specs -Wl,--gc-sections -lm \
        -o "$2" >/dev/null 2>&1 ||      # (ld 2.42 puts some notes on stdout)
        { echo "mcu_size.sh: $1 does not link for $3" >&2; return 1; }
    "${cc%gcc}size" "$2" | awk 'NR == 2 { print $1 + $2, $2 + $3 }'
}

printf '%-14s %-14s %10s %10s\n' version cpu "flash (B)" "RAM (B)"
for cpu in $cpus; do
    read -r f0 r0 < <(image "$here/mcu/stub.c" "$work/stub.elf" "$cpu")
    for v in "$@"; do
        read -r f r < <(image "$root/$v/nanossh.c" "$work/$v.elf" "$cpu")
        printf '%-14s %-14s %10d %10d\n' "$v" "$cpu" $((f - f0)) $((r - r0))
    done
done
