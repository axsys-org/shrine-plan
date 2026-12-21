#!/usr/bin/env bash
set -euo pipefail

# Compiles AOT-transpiled PLAN laws (ios/build/aot/clim_aot_*.c) into
# libclim_aot.a for sim, device, and/or host.
#
# Usage:
#   ./build-ios-aot.sh              # builds sim + device (regenerates C if bundle is newer)
#   ./build-ios-aot.sh --regen      # forces regeneration from clim-ios.bundle
#   ./build-ios-aot.sh host         # builds host libclim_aot.a
#   ./build-ios-aot.sh sim device   # builds specified targets

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
ENKI_DIR="${ENKI_DIR:-$REPO_DIR/../enki-three}"
BUNDLE="${AOT_BUNDLE:-$SCRIPT_DIR/build/clim-ios.bundle}"
AOT_DIR="${AOT_DIR:-$SCRIPT_DIR/build/aot}"
LIB_NAME="${AOT_LIB_NAME:-libclim_aot.a}"
OBJ_SUBDIR="${AOT_OBJ_SUBDIR:-aot}"
HOST_DIR="$SCRIPT_DIR/build/host"
IOS_MIN_VER="26.0"
SHARDS=8

unset CC CXX LD AR RANLIB STRIP NM CFLAGS CXXFLAGS LDFLAGS CPPFLAGS
unset NIX_CFLAGS_COMPILE NIX_LDFLAGS NIX_CC_WRAPPER_TARGET_HOST_arm64_apple_darwin
export DEVELOPER_DIR="${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}"

FORCE_REGEN=0
TARGETS=()
for arg in "$@"; do
  if [[ "$arg" == "--regen" ]]; then
    FORCE_REGEN=1
  else
    TARGETS+=("$arg")
  fi
done
if [[ ${#TARGETS[@]} -eq 0 ]]; then
  TARGETS=(sim device)
fi

if [[ ! -x "$HOST_DIR/plan_aot_gen" || "$SCRIPT_DIR/tools/plan_aot_gen.cpp" -nt "$HOST_DIR/plan_aot_gen" ]]; then
  echo "==> Rebuilding stale plan_aot_gen via ios/build-ios-host-tools.sh..."
  ENKI_DIR="$ENKI_DIR" bash "$SCRIPT_DIR/build-ios-host-tools.sh"
fi

if [[ "$FORCE_REGEN" -eq 1 || ! -f "$AOT_DIR/clim_aot_table.c" || "$BUNDLE" -nt "$AOT_DIR/clim_aot_table.c" || "$HOST_DIR/plan_aot_gen" -nt "$AOT_DIR/clim_aot_table.c" ]]; then
  echo "==> Generating AOT C sources from $BUNDLE..."
  mkdir -p "$AOT_DIR"
  rm -f "$AOT_DIR"/clim_aot_*.c "$AOT_DIR/clim_aot.h"
  "$HOST_DIR/plan_aot_gen" "$BUNDLE" "$AOT_DIR" "$SHARDS"
else
  echo "==> AOT C sources in $AOT_DIR are up to date (pass --regen to rebuild)."
fi

compile_target() {
  local target="$1"
  local sdk minflag cc ar common_arch out_dir obj_dir lib_dir
  if [[ "$target" == "sim" ]]; then
    sdk="iphonesimulator"
    minflag="-mios-simulator-version-min=${IOS_MIN_VER}"
    cc="$(xcrun --sdk "$sdk" --find clang)"
    ar="$(xcrun --sdk "$sdk" --find ar)"
    common_arch="-arch arm64 -isysroot $(xcrun --sdk "$sdk" --show-sdk-path) $minflag"
    out_dir="$SCRIPT_DIR/build/sim"
    obj_dir="$out_dir/obj/$OBJ_SUBDIR"
    lib_dir="$out_dir/lib"
  elif [[ "$target" == "device" ]]; then
    sdk="iphoneos"
    minflag="-miphoneos-version-min=${IOS_MIN_VER}"
    cc="$(xcrun --sdk "$sdk" --find clang)"
    ar="$(xcrun --sdk "$sdk" --find ar)"
    common_arch="-arch arm64 -isysroot $(xcrun --sdk "$sdk" --show-sdk-path) $minflag"
    out_dir="$SCRIPT_DIR/build/device"
    obj_dir="$out_dir/obj/$OBJ_SUBDIR"
    lib_dir="$out_dir/lib"
  elif [[ "$target" == "host" ]]; then
    cc="$(xcrun --sdk macosx --find clang)"
    ar="$(xcrun --sdk macosx --find ar)"
    common_arch="-arch arm64 -isysroot $(xcrun --sdk macosx --show-sdk-path)"
    out_dir="$HOST_DIR"
    obj_dir="$out_dir/obj/$OBJ_SUBDIR"
    lib_dir="$out_dir"
  else
    echo "Unknown target: $target" >&2
    exit 1
  fi

  mkdir -p "$obj_dir" "$lib_dir"
  rm -f "$obj_dir"/clim_aot_*.o
  local incs="-I$ENKI_DIR/pkg/axsys/include -I$ENKI_DIR/pkg/plan/include -I$AOT_DIR"
  local flags="$common_arch -std=c23 -O2 -DNDEBUG -DPL_AOT -pthread -Wno-unused-function -Wno-unused-label"

  echo "--> [$target] Compiling $LIB_NAME ($(ls "$AOT_DIR"/clim_aot_*.c | wc -l | tr -d ' ') files in parallel)..."
  local pids=()
  for src in "$AOT_DIR"/clim_aot_*.c; do
    local base
    base="$(basename "$src" .c)"
    "$cc" $flags $incs -c "$src" -o "$obj_dir/${base}.o" &
    pids+=($!)
  done
  for p in "${pids[@]}"; do wait "$p"; done

  rm -f "$lib_dir/$LIB_NAME"
  "$ar" rcs "$lib_dir/$LIB_NAME" "$obj_dir"/clim_aot_*.o
  ls -lh "$lib_dir/$LIB_NAME"
}

for t in "${TARGETS[@]}"; do
  compile_target "$t"
done
echo "ALL AOT LIBRARIES BUILT SUCCESSFULLY."
