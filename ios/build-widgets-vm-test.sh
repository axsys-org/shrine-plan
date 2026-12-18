#!/usr/bin/env bash
set -euo pipefail

# Builds (and optionally runs) the Gate A host VM round-trip & stress harness:
#   ios/build/host/test_widgets_vm
#
# Usage:
#   bash ios/build-widgets-vm-test.sh          # build only
#   bash ios/build-widgets-vm-test.sh --run    # build and run against clim-ios.bundle

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
ENKI_DIR="${ENKI_DIR:-$REPO_DIR/../enki-three}"
ENKI_DIR="$(cd "$ENKI_DIR" && pwd)"

RUN_TEST=0
RUN_BENCH=0
BUNDLE_PATH="$SCRIPT_DIR/build/clim-ios.bundle"
for arg in "$@"; do
  case "$arg" in
    --run) RUN_TEST=1 ;;
    --bench) RUN_BENCH=1 ;;
    *) BUNDLE_PATH="$arg" ;;
  esac
done

if [[ "${_SHRINE_WIDGETS_TEST_IN_NIX:-0}" != "1" ]]; then
  export PATH="/nix/var/nix/profiles/default/bin:/run/current-system/sw/bin:$PATH"
  exec nix --extra-experimental-features "nix-command flakes" develop "$ENKI_DIR" \
    --command env _SHRINE_WIDGETS_TEST_IN_NIX=1 ENKI_DIR="$ENKI_DIR" bash "$0" "$@"
fi

HOST_DIR="$SCRIPT_DIR/build/host"
AOT_DIR="$SCRIPT_DIR/build/aot"
WIDGETS_DIR="$SCRIPT_DIR/src/widgets"

if [[ ! -f "$HOST_DIR/libenki.a" ]]; then
  if [[ -f "$ENKI_DIR/build/release/lib/libenki.a" ]]; then
    cp -f "$ENKI_DIR/build/release/lib/libenki.a" "$HOST_DIR/libenki.a"
  else
    echo "error: missing $HOST_DIR/libenki.a — run bash ios/build-ios-host-tools.sh first" >&2
    exit 1
  fi
fi

if [[ ! -f "$HOST_DIR/libclim_aot.a" || ! -f "$AOT_DIR/clim_aot.h" ]]; then
  echo "error: missing host libclim_aot.a or clim_aot.h — run bash ios/build-ios-aot.sh --regen host first" >&2
  exit 1
fi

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

CURL_LIBS=()
if pkg-config --exists libcurl; then
  # shellcheck disable=SC2207
  CURL_LIBS=($(pkg-config --libs libcurl))
else
  CURL_LIBS=(-lcurl)
fi

echo "==> Building ios/build/host/test_widgets_vm..."
clang++ -std=c++20 -O2 -Wall -Wextra -Werror -Wno-unused-parameter \
  -Wno-unused-command-line-argument -mmacosx-version-min=26.0 \
  -I"$WIDGETS_DIR" \
  -I"$AOT_DIR" \
  -isystem "$ENKI_DIR/pkg/axsys/include" \
  -isystem "$ENKI_DIR/pkg/plan/include" \
  -isystem "$ENKI_DIR/pkg/enki/include" \
  "$WIDGETS_DIR/shrine_widgets_gc.cpp" \
  "$WIDGETS_DIR/shrine_widgets_abi.cpp" \
  "$WIDGETS_DIR/shrine_widgets_vm.cpp" \
  "$SCRIPT_DIR/tools/test_widgets_vm.cpp" \
  "$HOST_DIR/libclim_aot.a" \
  "$HOST_DIR/libenki.a" \
  "$HOST_DIR/libplan.a" \
  "$HOST_DIR/libaxsys.a" \
  "${EXTRA_LIBS[@]}" \
  "${NOGFX_LIBS[@]}" \
  "${CURL_LIBS[@]}" \
  -lgmp -llmdb -lcrypto -lsodium -lblake3 -lsecp256k1 \
  -liconv -lpthread -framework CoreFoundation -framework Security \
  -o "$HOST_DIR/test_widgets_vm"

ls -lh "$HOST_DIR/test_widgets_vm"

if [[ "$RUN_TEST" -eq 1 ]]; then
  echo "==> Running Gate A + Gate D harness against $BUNDLE_PATH..."
  "$HOST_DIR/test_widgets_vm" "$BUNDLE_PATH"
fi

if [[ "$RUN_BENCH" -eq 1 ]]; then
  echo "==> Running Gate E Release (-O2) benchmark against $BUNDLE_PATH..."
  "$HOST_DIR/test_widgets_vm" --bench "$BUNDLE_PATH"
fi
