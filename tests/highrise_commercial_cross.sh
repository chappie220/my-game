#!/usr/bin/env bash
# Optional AArch64 cross-platform witness for every denoising step, both precisions.
set -euo pipefail
cd "$(dirname "$0")/.."
out=build/commercial-cross
mkdir -p "$out"
args=(-std=c++23 -O3 -ffp-contract=off -fno-fast-math -I.
      engine/hillside/model/dit.cpp tests/highrise_commercial.cpp)
"${CXX:-g++}" "${args[@]}" -o "$out/host"
extra=()
if [[ -n "${CROSS_SYSROOT:-}" ]]; then extra+=(--sysroot="$CROSS_SYSROOT"); fi
"${CROSS_CXX:-aarch64-linux-gnu-g++}" "${extra[@]}" -static "${args[@]}" -o "$out/arm"
for name in commercial commercial_fp16; do
  model=assets/highrise/commercial/$name.bin
  "$out/host" "$model" "$out/$name.host"
  qemu-aarch64 -cpu cortex-a72 "$out/arm" "$model" "$out/$name.arm"
  cmp "$out/$name.host" "$out/$name.arm"
  echo "PASS $name: native vs AArch64 Cortex-A72 QEMU; 6 classes x 4 seeds x 13 states"
  sha256sum "$out/$name.host" "$out/$name.arm"
done
