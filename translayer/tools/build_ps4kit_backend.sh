#!/usr/bin/env bash
# Build the pinned ps4-kit RADV/VideoOut backend for APEX TransLayer.
# Requires the OpenOrbis SDK, clang/LLVM 21, CMake, Ninja, Meson, glslangValidator,
# Python 3, and the Python packages mako, PyYAML and packaging.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
KIT="$ROOT/upstream/ps4-kit"
: "${OPENORBIS:=/opt/pacbrew/ps4/openorbis}"
: "${PSB:=$HOME/ps4kit-build}"
export OPENORBIS PSB
export PS4_SYSROOT="${PS4_SYSROOT:-$PSB/sysroot}"
export PS4_MESA_BUILD="${PS4_MESA_BUILD:-$PSB/build/mesa}"
export JOBS="${JOBS:-$(nproc)}"

if [[ ! -f "$KIT/gpu/build-mesa.sh" || ! -f "$KIT/toolchain/build-libcxx.sh" ]]; then
    echo "Pinned ps4-kit submodule is missing; run git submodule update --init translayer/upstream/ps4-kit" >&2
    exit 1
fi
if [[ ! -f "$OPENORBIS/link.x" ]]; then
    echo "OpenOrbis SDK not found at $OPENORBIS (set OPENORBIS to its root)" >&2
    exit 1
fi
for tool in clang-21 clang++-21 ld.lld-21 llvm-ar-21 cmake ninja meson glslangValidator python3; do
    command -v "$tool" >/dev/null 2>&1 || { echo "Missing required tool: $tool" >&2; exit 1; }
done

mkdir -p "$PSB/src" "$PSB/build" "$PSB/logs" "$PSB/out" "$PS4_SYSROOT"
python3 -m pip install --user --disable-pip-version-check 'mako' 'PyYAML' 'packaging'

# The upstream kit owns its libc overlay, signal-context ABI and libc++ 21 build.
bash "$KIT/toolchain/build-libcxx.sh"
# Build Mesa 26.0.8 + the pinned PS4 patch series into static RADV archives.
bash "$KIT/gpu/build-mesa.sh"

archives=(
  src/amd/vulkan/libvulkan_radeon.a
  src/amd/common/libamd_common.a
  src/amd/compiler/libaco.a
  src/amd/addrlib/libaddrlib.a
  src/vulkan/util/libvulkan_util.a
  src/compiler/spirv/libvtn.a
  src/compiler/nir/libnir.a
  src/compiler/libcompiler.a
  src/util/libxmlconfig.a
  src/util/libmesa_util.a
  src/util/libmesa_util_simd.a
  src/util/libmesa_util_clflush.a
  src/util/libmesa_util_clflushopt.a
  src/util/libparson.a
  src/util/blake3/libblake3.a
  src/c11/impl/libmesa_util_c11.a
)
for archive in "${archives[@]}"; do
    test -s "$PS4_MESA_BUILD/$archive" || { echo "Missing RADV archive: $PS4_MESA_BUILD/$archive" >&2; exit 1; }
done
test -s "$PS4_SYSROOT/lib/libc++.a"
test -s "$PS4_SYSROOT/lib/libc++abi.a"
echo "ps4-kit RADV backend is ready."
echo "PS4_SYSROOT=$PS4_SYSROOT"
echo "PS4_MESA_BUILD=$PS4_MESA_BUILD"
echo "Build APEX with: make -C $ROOT PS4_KIT_MESA=1"
