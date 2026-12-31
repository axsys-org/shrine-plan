#!/usr/bin/env bash
set -euo pipefail

# Cross-compiles the Enki/PLAN VM + Nogfx Metal + HarfBuzz-GPU + UIKit input
# runtime into static libraries and Metal shader libraries for:
#   - sim    (arm64-iphonesimulator, Metal 3.2)
#   - device (arm64-iphoneos, Metal 4.0)

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
ENKI_DIR="${ENKI_DIR:-$REPO_DIR/../enki-three}"
NOGFX_DIR="${NOGFX_DIR:-$REPO_DIR/../no-gfx}"
UPSTREAM_NOGFX="${UPSTREAM_NOGFX:-/nix/store/r81n518698dfr3fy2rs2dvxqfy3iv87x-source}"
HB_GPU_SHADER_INC="${HB_GPU_SHADER_INC:-$ENKI_DIR/.worlds/shuin-talmud/src}"

IOS_MIN_VER="26.0"
NCPU="$(sysctl -n hw.ncpu)"

# Clear Nix compiler wrapper env vars so Xcode toolchain is used cleanly.
unset CC CXX LD AR RANLIB STRIP NM CFLAGS CXXFLAGS LDFLAGS CPPFLAGS
unset NIX_CFLAGS_COMPILE NIX_LDFLAGS NIX_CC_WRAPPER_TARGET_HOST_arm64_apple_darwin
export DEVELOPER_DIR="${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}"

build_target() {
  local target="$1"
  local sdk minflag metal_std
  if [[ "$target" == "sim" ]]; then
    sdk="iphonesimulator"
    minflag="-mios-simulator-version-min=${IOS_MIN_VER}"
    metal_std="metal3.2"
  elif [[ "$target" == "device" ]]; then
    sdk="iphoneos"
    minflag="-miphoneos-version-min=${IOS_MIN_VER}"
    metal_std="metal4.0"
  else
    echo "Unknown target: $target (expected sim or device)" >&2
    exit 1
  fi

  local sdk_path
  sdk_path="$(xcrun --sdk "$sdk" --show-sdk-path)"
  local cc cxx ar
  cc="$(xcrun --sdk "$sdk" --find clang)"
  cxx="$(xcrun --sdk "$sdk" --find clang++)"
  ar="$(xcrun --sdk "$sdk" --find ar)"

  local deps_prefix="$SCRIPT_DIR/deps/$target"
  local out_dir="$SCRIPT_DIR/build/$target"
  local gen_dir="$out_dir/generated"
  local obj_dir="$out_dir/obj"
  local lib_dir="$out_dir/lib"
  mkdir -p "$gen_dir" "$obj_dir"/{axsys,plan,enki,nogfx,font,input} "$lib_dir"

  echo "================ Building iOS runtime for $target ($sdk) ================"

  # Generate plangrm headers directly from ENKI_DIR so they never drift.
  python3 "$ENKI_DIR/tools/plangrm/generate.py" --output "$gen_dir/plangrm_passes.inc"
  python3 "$ENKI_DIR/tools/plangrm/version.py" "$gen_dir/plangrm_version.h" \
    "$ENKI_DIR/pkg/plan/src/plangrm_native.c" \
    "$ENKI_DIR/tools/plangrm/generate.py" \
    "$ENKI_DIR/tools/plangrm/bst.rvr" \
    "$ENKI_DIR/tools/plangrm/plangrm.rvr" \
    "$ENKI_DIR/pkg/plan/src/nat.c" \
    "$ENKI_DIR/pkg/plan/include/plan/plangrm.h" \
    "$ENKI_DIR/pkg/plan/include/plan/bytecode.h" \
    "$ENKI_DIR/pkg/plan/include/plan/value.h" \
    "$ENKI_DIR/pkg/plan/include/plan/build.h"

  local common_arch="-arch arm64 -isysroot $sdk_path $minflag"
  local common_inc="-I$SCRIPT_DIR/shims -I$deps_prefix/include -I$deps_prefix/include/freetype2 -I$SCRIPT_DIR/deps/common/include -I$NOGFX_DIR/include"
  local axsys_inc="-I$ENKI_DIR/pkg/axsys/include"
  local plan_inc="-I$gen_dir -I$ENKI_DIR/pkg/plan/include $axsys_inc"
  local enki_inc="-I$ENKI_DIR/pkg/enki/include $plan_inc"

  local cflags_base="$common_arch -std=c23 -O2 -DNDEBUG -D_GNU_SOURCE -pthread -Wno-gnu-label-as-value -Wno-unused-function"

  # 1. libaxsys.a (exclude WASM-only sources, matching enki Makefile)
  echo "--> [$target] libaxsys.a"
  rm -f "$obj_dir"/axsys/*.o
  local pids=()
  for src in "$ENKI_DIR"/pkg/axsys/src/*.c; do
    local base
    base="$(basename "$src" .c)"
    case "$base" in
      profile_wasm) continue ;;
    esac
    "$cc" $cflags_base $axsys_inc $common_inc -c "$src" -o "$obj_dir/axsys/${base}.o" &
    pids+=($!)
  done
  for p in "${pids[@]}"; do wait "$p"; done
  rm -f "$lib_dir/libaxsys.a"
  "$ar" rcs "$lib_dir/libaxsys.a" "$obj_dir"/axsys/*.o

  # 2. libplan.a (+ bridge.cpp; exclude WASM-only sources, matching enki Makefile)
  echo "--> [$target] libplan.a"
  rm -f "$obj_dir"/plan/*.o
  pids=()
  for src in "$ENKI_DIR"/pkg/plan/src/*.c; do
    local base
    base="$(basename "$src" .c)"
    case "$base" in
      host_wasm_io|nat_wasm|host_wasm|store_silo_wasm|rplan_coord) continue ;;
    esac
    "$cc" $cflags_base -DPL_AOT -DPL_NOGFX -DPL_MESA -DPL_STORE_REGION_BYTES='((size_t)1<<31)' -DCN_ARENA_CAP='((size_t)64<<20)' $plan_inc $common_inc -c "$src" -o "$obj_dir/plan/${base}.o" &
    pids+=($!)
  done
  # bridge.cpp: uses explicit ng_set_render_thread() and Apple libicucore unversioned symbols
  "$cxx" $common_arch -std=c++20 -O2 -DNDEBUG -DPL_AOT -DPL_NOGFX -DU_DISABLE_RENAMING=1 \
    -include "$SCRIPT_DIR/src/shrine_uikit_bridge.h" \
    -I"$ENKI_DIR/pkg/nogfx/include" $common_inc \
    -c "$ENKI_DIR/pkg/nogfx/src/bridge.cpp" -o "$obj_dir/plan/bridge.o" &
  pids+=($!)
  for p in "${pids[@]}"; do wait "$p"; done
  rm -f "$lib_dir/libplan.a"
  "$ar" rcs "$lib_dir/libplan.a" "$obj_dir"/plan/*.o

  # 3. libenki.a (replacing http.c with enki_http_ios.mm)
  echo "--> [$target] libenki.a"
  rm -f "$obj_dir"/enki/*.o
  pids=()
  for name in actor bundle bundle_macos wisp; do
    "$cc" $cflags_base -DPL_AOT -DPL_NOGFX -DPL_MESA $enki_inc $common_inc \
      -c "$ENKI_DIR/pkg/enki/src/${name}.c" -o "$obj_dir/enki/${name}.o" &
    pids+=($!)
  done
  "$cxx" $common_arch -ObjC++ -fobjc-arc -std=c++20 -O2 -DNDEBUG -DPL_AOT \
    -I"$ENKI_DIR/pkg/enki/src" $enki_inc $common_inc \
    -c "$SCRIPT_DIR/src/enki_http_ios.mm" -o "$obj_dir/enki/enki_http_ios.o" &
  pids+=($!)
  for p in "${pids[@]}"; do wait "$p"; done
  rm -f "$lib_dir/libenki.a"
  "$ar" rcs "$lib_dir/libenki.a" "$obj_dir"/enki/*.o

  # 3b. libenki_mesa.a (Rust Mesa UDP crypto/transport cross-compiled for iOS)
  local rust_target mesa_tdir
  if [[ "$target" == "sim" ]]; then
    rust_target="aarch64-apple-ios-sim"
    mesa_tdir="$ENKI_DIR/build/mesa-ios-sim"
  else
    rust_target="aarch64-apple-ios"
    mesa_tdir="$ENKI_DIR/build/mesa-ios-device"
  fi
  echo "--> [$target] libenki_mesa.a ($rust_target)"
  cargo build --manifest-path "$ENKI_DIR/pkg/mesa/Cargo.toml" --locked --release \
    --target "$rust_target" --target-dir "$mesa_tdir"
  cp -f "$mesa_tdir/$rust_target/release/libenki_mesa.a" "$lib_dir/libenki_mesa.a"

  # 4. libnogfx.a (Metal 3.2 on Simulator, Upstream Metal 4 on Device)
  echo "--> [$target] libnogfx.a"
  rm -f "$obj_dir"/nogfx/*.o "$lib_dir/libnogfx.a"
  if [[ "$target" == "sim" ]]; then
    "$cxx" $common_arch -ObjC++ -fobjc-arc -std=c++20 -O2 -DNDEBUG \
      -DNOGFX_STATIC $common_inc \
      -c "$SCRIPT_DIR/src/nogfx_metal3.mm" -o "$obj_dir/nogfx/nogfx_metal3.o"
  else
    "$cxx" $common_arch -ObjC++ -std=c++20 -O2 -DNDEBUG \
      -I"$UPSTREAM_NOGFX/include" \
      -c "$UPSTREAM_NOGFX/src/NoGraphicsAPIMetal.mm" -o "$obj_dir/nogfx/NoGraphicsAPIMetal.o"
    "$cxx" $common_arch -std=c++20 -O2 -DNDEBUG -fno-strict-aliasing -DNOGFX_STATIC \
      -I"$UPSTREAM_NOGFX/include" -I"$NOGFX_DIR/include" \
      -c "$NOGFX_DIR/src/nogfx.cpp" -o "$obj_dir/nogfx/nogfx.o"
  fi
  "$ar" rcs "$lib_dir/libnogfx.a" "$obj_dir"/nogfx/*.o

  # 5. libshrine_font_hb.a (includes hb-gpu.cc, hb-gpu-draw.cc, hb-gpu-paint.cc from HarfBuzz 14.5.1)
  echo "--> [$target] libshrine_font_hb.a"
  "$cc" $common_arch -std=c11 -O2 -DNDEBUG \
    -I"$NOGFX_DIR/include" -I"$deps_prefix/include" -I"$deps_prefix/include/harfbuzz" \
    -c "$NOGFX_DIR/src/shrine_font_hb.c" -o "$obj_dir/font/shrine_font_hb.o"
  for hbg in hb-gpu hb-gpu-draw hb-gpu-paint; do
    "$cxx" $common_arch -std=c++17 -O2 -DNDEBUG -fno-rtti -fno-exceptions \
      -I"$SCRIPT_DIR/.src/harfbuzz-14.5.1/src" -I"$deps_prefix/include/harfbuzz" \
      -c "$SCRIPT_DIR/.src/harfbuzz-14.5.1/src/${hbg}.cc" -o "$obj_dir/font/${hbg}.o"
  done
  rm -f "$lib_dir/libshrine_font_hb.a"
  "$ar" rcs "$lib_dir/libshrine_font_hb.a" \
    "$obj_dir/font/shrine_font_hb.o" \
    "$obj_dir/font/hb-gpu.o" \
    "$obj_dir/font/hb-gpu-draw.o" \
    "$obj_dir/font/hb-gpu-paint.o"

  # 6. libshrine_input_uikit.a
  echo "--> [$target] libshrine_input_uikit.a"
  "$cxx" $common_arch -ObjC++ -fobjc-arc -std=c++20 -O2 -DNDEBUG \
    $common_inc -I"$SCRIPT_DIR/src" \
    -c "$SCRIPT_DIR/src/shrine_input_uikit.mm" -o "$obj_dir/input/shrine_input_uikit.o"
  rm -f "$lib_dir/libshrine_input_uikit.a"
  "$ar" rcs "$lib_dir/libshrine_input_uikit.a" "$obj_dir/input/shrine_input_uikit.o"

  # 7. Metal shader library (medium.metallib)
  if [[ -f "$out_dir/medium.metallib" && "$out_dir/medium.metallib" -nt "$REPO_DIR/src/foil/clim/shaders/medium.metal" ]]; then
    echo "--> [$target] medium.metallib up to date"
  else
    echo "--> [$target] medium.metallib ($metal_std)"
    xcrun --sdk "$sdk" metal -std="$metal_std" $minflag \
      -I"$HB_GPU_SHADER_INC" \
      -c "$REPO_DIR/src/foil/clim/shaders/medium.metal" \
      -o "$out_dir/medium.air"
    xcrun --sdk "$sdk" metallib "$out_dir/medium.air" -o "$out_dir/medium.metallib"
    rm -f "$out_dir/medium.air"
  fi

  echo "--> [$target] Runtime built cleanly!"
  ls -lh "$lib_dir"/*.a "$out_dir/medium.metallib"
}

if [[ $# -eq 0 ]]; then
  build_target sim
  build_target device
else
  for t in "$@"; do
    build_target "$t"
  done
fi
echo "ALL iOS RUNTIMES BUILT SUCCESSFULLY."
