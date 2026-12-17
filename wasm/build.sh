#!/usr/bin/env bash
# Compile each plugin's DSP header (the same file the VST3 uses) to a standalone .wasm
# that the demo page's AudioWorklet loads.  Usage:  bash wasm/build.sh
#
# Finds em++ in this order: on PATH (CI), $EMSDK, then ../../lib/emsdk next to this repo.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$here/.." && pwd)"
site="$repo/site"

if command -v em++ > /dev/null 2>&1; then
  emxx="em++"
else
  emsdk="${EMSDK:-$repo/../../lib/emsdk}"
  emxx="$emsdk/upstream/emscripten/em++"
  [ -x "$emxx.exe" ] && emxx="$emxx.exe"   # Windows: call the exe directly (emsdk_env.sh does not set PATH under Git Bash)
fi

build() { # name  plugin-folder
  local name="$1" plugin="$2"
  mkdir -p "$site/$name"
  "$emxx" "$here/$name.cpp" -I "$repo/plugins/$plugin/Source" -I "$repo/plugins/$plugin/Source/dsp" -std=c++17 -O3 -fno-exceptions -fno-rtti \
    --no-entry -sSTANDALONE_WASM -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=16MB \
    -o "$site/$name/$name.wasm"
  echo "built $name.wasm ($(wc -c < "$site/$name/$name.wasm") bytes)"
}

build widechorus WideChorus
build finetune FineTune
build relativecomp RelativeComp
build spacepan SpacePan
build cleardrive ClearDrive
