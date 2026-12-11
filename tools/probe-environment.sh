#!/usr/bin/env bash
# Read-only diagnostics. Missing tools are reported individually.
set -u
cat /etc/os-release
uname -srmo
lscpu | LC_ALL=C cat
free -h
lspci -k | grep -A3 -E 'VGA|3D controller|Display controller'
printf 'session=%s wayland=%s x11=%s sdk=%s\n' "${XDG_SESSION_TYPE:-}" "${WAYLAND_DISPLAY:-}" "${DISPLAY:-}" "${VULKAN_SDK:-system}"
for tool in clang++ cmake ninja glslc spirv-val; do "$tool" --version; done
pacman -Q sdl3 vulkan-headers vulkan-icd-loader vulkan-validation-layers shaderc glm gtest
vulkaninfo --summary
