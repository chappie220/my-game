#!/usr/bin/env bash
# Optional Linux target witness. Use a matching sysroot and QEMU guest libraries.
# Requires g++, aarch64-linux-gnu-g++ and qemu-aarch64 on PATH.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
out=build/hillside-cross
mkdir -p "$out"
args=(-std=c++23 -O3 -ffp-contract=off -fno-fast-math -I.
      engine/hillside/model/dit.cpp tests/hillside_core_cross.cpp)
"${CXX:-g++}" "${args[@]}" -o "$out/host"
extra=()
if [[ -n "${CROSS_SYSROOT:-}" ]]; then extra+=(--sysroot="$CROSS_SYSROOT"); fi
"${CROSS_CXX:-aarch64-linux-gnu-g++}" "${extra[@]}" "${args[@]}" -o "$out/arm"
for stage in a b; do
  for precision in fp32 fp16; do
    model=assets/hillside/$stage/dit_$precision.bin
    stem="$out/${stage}_$precision"
    "$out/host" "$model" "$stem.host"
    qemu-aarch64 -cpu cortex-a72 -L "${ARM_LIBS:-/usr/aarch64-linux-gnu}" \
      "$out/arm" "$model" "$stem.arm"
    cmp "$stem.host" "$stem.arm"
    echo "PASS $stage $precision: native vs AArch64 Cortex-A72 QEMU, 3 seeds x 13 states"
    sha256sum "$stem.host" "$stem.arm"
  done
done
