#!/usr/bin/env bash
set -euo pipefail

# Builds macOS host tools needed by the iOS bundle and AOT pipeline against the
# current Enki checkout so plan_aot_gen, export_pack, and wisp never drift from
# libplan.a / aot.c / aot_rt.h.
#
# Outputs:
#   ios/build/host/wisp
#   ios/build/host/libenki.a
#   ios/build/host/libplan.a
#   ios/build/host/libaxsys.a
#   ios/build/host/plan_aot_gen
#   ios/build/export_pack

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
ENKI_DIR="${ENKI_DIR:-$REPO_DIR/../enki-three}"
ENKI_DIR="$(cd "$ENKI_DIR" && pwd)"

if [[ "${_SHRINE_IOS_HOST_IN_NIX:-0}" != "1" ]]; then
  export PATH="/nix/var/nix/profiles/default/bin:/run/current-system/sw/bin:$PATH"
  exec nix --extra-experimental-features "nix-command flakes" develop "$ENKI_DIR" \
    --command env _SHRINE_IOS_HOST_IN_NIX=1 ENKI_DIR="$ENKI_DIR" bash "$0" "$@"
fi

NCPU="$(sysctl -n hw.ncpu)"
HOST_DIR="$SCRIPT_DIR/build/host"
mkdir -p "$HOST_DIR"

BUILD_SUB="release"
if [[ -n "${SLJIT_DIR:-}" ]]; then
  BUILD_SUB="release-sljit"
fi
ENKI_BUILD="$ENKI_DIR/build/$BUILD_SUB"

echo "==> Building Enki host runtime ($BUILD_SUB) from $ENKI_DIR..."
make -C "$ENKI_DIR" BUILD_TYPE=release LTO_CFLAGS= -j"$NCPU" \
  "build/$BUILD_SUB/bin/wisp" \
  "build/$BUILD_SUB/lib/libenki.a" \
  "build/$BUILD_SUB/lib/libplan.a" \
  "build/$BUILD_SUB/lib/libaxsys.a"

cp -f "$ENKI_BUILD/bin/wisp" "$HOST_DIR/wisp"
cp -f "$ENKI_BUILD/lib/libenki.a" "$HOST_DIR/libenki.a"
cp -f "$ENKI_BUILD/lib/libplan.a" "$HOST_DIR/libplan.a"
cp -f "$ENKI_BUILD/lib/libaxsys.a" "$HOST_DIR/libaxsys.a"

MESA_LIB="$ENKI_DIR/build/mesa/release/libenki_mesa.a"
EXTRA_LIBS=()
if [[ -f "$MESA_LIB" ]]; then
  EXTRA_LIBS+=("$MESA_LIB")
fi

NOGFX_PKGS=(nogfx shrine-input-sdl shrine-font-hb freetype2 icu-uc icu-i18n)
NOGFX_LIBS=()
if pkg-config --exists "${NOGFX_PKGS[@]}"; then
  # shellcheck disable=SC2207
  NOGFX_LIBS=($(pkg-config --libs "${NOGFX_PKGS[@]}"))
fi

COMMON_LIBS=(
  "$HOST_DIR/libplan.a"
  "$HOST_DIR/libaxsys.a"
  "${EXTRA_LIBS[@]}"
  "${NOGFX_LIBS[@]}"
  -lgmp -llmdb -lcrypto -lsodium -lblake3 -lsecp256k1
  -liconv -lpthread
)

echo "==> Building ios/build/host/plan_aot_gen..."
clang++ -std=c++20 -O2 -DNDEBUG -mmacosx-version-min=26.0 \
  -I"$ENKI_DIR/pkg/axsys/include" \
  -I"$ENKI_DIR/pkg/plan/include" \
  "$SCRIPT_DIR/tools/plan_aot_gen.cpp" \
  "${COMMON_LIBS[@]}" \
  -o "$HOST_DIR/plan_aot_gen"

echo "==> Building ios/build/export_pack..."
clang -std=c23 -O2 -DNDEBUG -mmacosx-version-min=26.0 \
  -I"$ENKI_DIR/pkg/axsys/include" \
  -I"$ENKI_DIR/pkg/plan/include" \
  -I"$ENKI_DIR/pkg/plan/src" \
  "$SCRIPT_DIR/tools/export_pack.c" \
  "${COMMON_LIBS[@]}" -lc++ \
  -o "$SCRIPT_DIR/build/export_pack"

ls -lh "$HOST_DIR/wisp" "$HOST_DIR/plan_aot_gen" "$SCRIPT_DIR/build/export_pack"
echo "ALL iOS HOST TOOLS BUILT SUCCESSFULLY."
