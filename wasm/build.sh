#!/usr/bin/env bash
# Compile each plugin's DSP (the same files the VST3 uses) to the .wasm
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

build() { # name  plugin-folder  [another plugin whose sound code it uses]
  local name="$1" plugin="$2"
  mkdir -p "$site/$name"
  "$emxx" "$here/$name.cpp" -I "$repo/plugins/$plugin/Source" -I "$repo/plugins/$plugin/Source/dsp" ${3:+-I "$repo/plugins/$3/Source/dsp"} -std=c++17 -O3 -fno-exceptions -fno-rtti \
    --no-entry -sSTANDALONE_WASM -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=16MB \
    -o "$site/$name/$name.wasm"
  echo "built $name.wasm ($(wc -c < "$site/$name/$name.wasm") bytes)"
}

build widechorus WideChorus
build finetune FineTune
build relativecomp RelativeComp
build spacepan SpacePan
build cleardrive ClearDrive
build plainreverb PlainReverb SpacePan
build plaindelay PlainDelay
build plaineq PlainEQ

# TuneSampler: the plugin's sources over sfizz and parts of JUCE, so it has a CMake project of its own.
# Needs cmake, and ninja or make ($CMAKE and $NINJA name them when they are not on PATH).
cm="${CMAKE:-cmake}"
if [ -n "${NINJA:-}" ]; then make=(-G Ninja "-DCMAKE_MAKE_PROGRAM=$NINJA")
elif command -v ninja > /dev/null 2>&1; then make=(-G Ninja)
else make=(-G "Unix Makefiles"); fi
em_dir="$(dirname "$(command -v "$emxx")")"
mkdir -p "$site/tunesampler"
(
  cd "$repo"
  "$cm" -S wasm/tunesampler -B build-wasm "${make[@]}" -DCMAKE_BUILD_TYPE=Release \
    "-DCMAKE_TOOLCHAIN_FILE=$em_dir/cmake/Modules/Platform/Emscripten.cmake"
  "$cm" --build build-wasm --parallel
)
echo "built tunesampler.wasm ($(wc -c < "$site/tunesampler/tunesampler.wasm") bytes)"
