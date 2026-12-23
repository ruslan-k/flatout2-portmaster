#!/usr/bin/env bash
set -euo pipefail

# Builds libfo2_d3d9opt.so (ARM64 Cortex-A35 optimized d3d9_gles + NEON VP3 video plugin)
# Requires:
#   - Zig compiler (zig c++) in PATH or ZIG=/path/to/zig
#   - Upstream flatout2-portmaster headers:
#       git clone https://github.com/manuelpllull/flatout2-portmaster.git
#       UPSTREAM_DIR=/path/to/flatout2-portmaster ./opt-src/build.sh

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
UPSTREAM_DIR="${UPSTREAM_DIR:-$REPO_DIR/../flatout2-portmaster}"
ZIG="${ZIG:-$(command -v zig || echo /home/linuxbrew/.linuxbrew/bin/zig)}"
OUT_FILE="${OUT_FILE:-$REPO_DIR/portmaster/flatout2/libfo2_d3d9opt.so}"

RT="$UPSTREAM_DIR/runtime"
SDK="$RT/sdk/include"
DXVK="$SDK/dxvk/native"
MOJO="$UPSTREAM_DIR/third_party/mojoshader"

if [ ! -d "$SDK" ] || [ ! -d "$MOJO" ]; then
  echo "ERROR: Upstream headers not found in UPSTREAM_DIR=$UPSTREAM_DIR" >&2
  echo "Clone https://github.com/manuelpllull/flatout2-portmaster and set UPSTREAM_DIR=/path/to/flatout2-portmaster" >&2
  exit 1
fi

mkdir -p "$(dirname "$OUT_FILE")"

"$ZIG" c++ \
  -target aarch64-linux-gnu.2.28 -mcpu=cortex_a35 -O3 -DNDEBUG -fno-strict-aliasing -fno-math-errno -std=c++17 \
  -shared -fPIC \
  -DNFS_R36S -DNFS_GLES \
  -DSUPPORT_PROFILE_ARB1=0 -DSUPPORT_PROFILE_ARB1_NV=0 -DSUPPORT_PROFILE_HLSL=0 -DSUPPORT_PROFILE_METAL=0 \
  -DSUPPORT_PROFILE_D3D=0 -DSUPPORT_PROFILE_BYTECODE=0 -DSUPPORT_PROFILE_SPIRV=0 -DSUPPORT_PROFILE_GLSPIRV=0 \
  -DMOJOSHADER_DEPTH_CLIPPING -DMOJOSHADER_FLIP_RENDERTARGET \
  -I"$SCRIPT_DIR" -I"$MOJO" -I"$SDK/dxvk" -I"$DXVK" -I"$DXVK/windows" -I"$DXVK/directx" -I"$SDK" -I"$SDK/SDL2" \
  "$SCRIPT_DIR/fo2_d3d9opt_plugin.cpp" \
  -Wl,--allow-shlib-undefined -Wl,-s \
  -o "$OUT_FILE"

nm -D "$OUT_FILE" | grep -E "opt_Direct3DCreate9|opt_getD3D9PresentCount"
ls -lh "$OUT_FILE"
