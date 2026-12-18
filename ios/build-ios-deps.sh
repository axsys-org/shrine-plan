#!/usr/bin/env bash
# Cross-compile static iOS (arm64 simulator + arm64 device) third-party deps
# required by Enki + Nogfx + HarfBuzz-GPU + FreeType for the Shrine CLIM iPhone app.
set -euo pipefail

IOS_DIR="$(cd "$(dirname "$0")" && pwd)"
SRC_DIR="$IOS_DIR/.src"
DEPS_DIR="$IOS_DIR/deps"
mkdir -p "$SRC_DIR" "$DEPS_DIR/common/include"

# 1. Copy ICU headers (iOS ships /usr/lib/libicucore.tbd at runtime)
if [ ! -d "$DEPS_DIR/common/include/unicode" ]; then
  ICU_INC=""
  for d in /nix/store/*icu4c*-dev/include/unicode /opt/homebrew/opt/icu4c/include/unicode; do
    if [ -d "$d" ]; then ICU_INC="$d"; break; fi
  done
  if [ -z "$ICU_INC" ]; then echo "ERROR: no ICU headers found" >&2; exit 1; fi
  cp -R "$ICU_INC" "$DEPS_DIR/common/include/unicode"
  chmod -R u+w "$DEPS_DIR/common/include/unicode"
fi

# 2. Fetch / unpack source trees once
fetch_tar() {
  local name="$1" url="$2" dir="$3"
  if [ ! -d "$SRC_DIR/$dir" ]; then
    echo "==> Fetching $name..."
    curl -fsSL "$url" -o "$SRC_DIR/$name"
    tar -xf "$SRC_DIR/$name" -C "$SRC_DIR"
    rm -f "$SRC_DIR/$name"
  fi
}

# GMP 6.3.0
fetch_tar "gmp-6.3.0.tar.xz" "https://gmplib.org/download/gmp/gmp-6.3.0.tar.xz" "gmp-6.3.0"

# LMDB
if [ ! -d "$SRC_DIR/lmdb" ]; then
  echo "==> Cloning lmdb..."
  git clone --depth=1 --branch LMDB_0.9.33 https://github.com/LMDB/lmdb.git "$SRC_DIR/lmdb"
fi

# BLAKE3
if [ ! -d "$SRC_DIR/blake3" ]; then
  local_b3="$(ls /nix/store/*crate-blake3-1.8.*.tar.gz 2>/dev/null | head -n 1 || true)"
  if [ -n "$local_b3" ]; then
    mkdir -p "$SRC_DIR/blake3"
    tar -xzf "$local_b3" --strip-components=1 -C "$SRC_DIR/blake3"
  else
    git clone --depth=1 https://github.com/BLAKE3-team/BLAKE3.git "$SRC_DIR/blake3"
  fi
fi

# secp256k1
if [ ! -d "$SRC_DIR/secp256k1" ]; then
  echo "==> Cloning secp256k1..."
  git clone --depth=1 --branch v0.7.0 https://github.com/bitcoin-core/secp256k1.git "$SRC_DIR/secp256k1"
fi

# libsodium
fetch_tar "libsodium-1.0.20.tar.gz" "https://download.libsodium.org/libsodium/releases/libsodium-1.0.20-stable.tar.gz" "libsodium-stable"

# FreeType 2.13.3
fetch_tar "freetype-2.13.3.tar.xz" "https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.xz" "freetype-2.13.3"

# HarfBuzz 14.5.1 (with hb-gpu!)
fetch_tar "harfbuzz-14.5.1.tar.xz" "https://github.com/harfbuzz/harfbuzz/releases/download/14.5.1/harfbuzz-14.5.1.tar.xz" "harfbuzz-14.5.1"

build_target() {
  local KIND="$1" # sim or device
  local SDK MIN_FLAG TRIPLE
  if [ "$KIND" = "sim" ]; then
    SDK="iphonesimulator"
    MIN_FLAG="-mios-simulator-version-min=26.0"
    TRIPLE="arm64-apple-ios26.0-simulator"
  else
    SDK="iphoneos"
    MIN_FLAG="-miphoneos-version-min=26.0"
    TRIPLE="arm64-apple-ios26.0"
  fi

  local SDKROOT CC CXX AR RANLIB PREFIX BLD
  SDKROOT="$(xcrun --sdk "$SDK" --show-sdk-path)"
  CC="$(xcrun --sdk "$SDK" -f clang)"
  CXX="$(xcrun --sdk "$SDK" -f clang++)"
  AR="$(xcrun --sdk "$SDK" -f ar)"
  RANLIB="$(xcrun --sdk "$SDK" -f ranlib)"
  PREFIX="$DEPS_DIR/$KIND"
  BLD="$IOS_DIR/.build-deps-$KIND"
  mkdir -p "$PREFIX/lib" "$PREFIX/include" "$BLD"

  local COMMON_FLAGS="-arch arm64 -isysroot $SDKROOT $MIN_FLAG -O2 -fPIC"
  local NCPU
  NCPU="$(sysctl -n hw.ncpu)"

  echo "================ Building iOS deps for $KIND ($SDK) ================"

  # 1. LMDB
  if [ ! -f "$PREFIX/lib/liblmdb.a" ]; then
    echo "--> [$KIND] lmdb"
    mkdir -p "$BLD/lmdb"
    "$CC" $COMMON_FLAGS -DMDB_USE_ROBUST=0 -c "$SRC_DIR/lmdb/libraries/liblmdb/mdb.c" -o "$BLD/lmdb/mdb.o"
    "$CC" $COMMON_FLAGS -DMDB_USE_ROBUST=0 -c "$SRC_DIR/lmdb/libraries/liblmdb/midl.c" -o "$BLD/lmdb/midl.o"
    "$AR" rcs "$PREFIX/lib/liblmdb.a" "$BLD/lmdb/mdb.o" "$BLD/lmdb/midl.o"
    cp "$SRC_DIR/lmdb/libraries/liblmdb/lmdb.h" "$PREFIX/include/"
  fi

  # 2. BLAKE3
  if [ ! -f "$PREFIX/lib/libblake3.a" ]; then
    echo "--> [$KIND] blake3"
    mkdir -p "$BLD/blake3"
    local B3C="$SRC_DIR/blake3/c"
    "$CC" $COMMON_FLAGS -DBLAKE3_USE_NEON=1 -I"$B3C" -c "$B3C/blake3.c" -o "$BLD/blake3/blake3.o"
    "$CC" $COMMON_FLAGS -DBLAKE3_USE_NEON=1 -I"$B3C" -c "$B3C/blake3_dispatch.c" -o "$BLD/blake3/blake3_dispatch.o"
    "$CC" $COMMON_FLAGS -DBLAKE3_USE_NEON=1 -I"$B3C" -c "$B3C/blake3_portable.c" -o "$BLD/blake3/blake3_portable.o"
    "$CC" $COMMON_FLAGS -DBLAKE3_USE_NEON=1 -I"$B3C" -c "$B3C/blake3_neon.c" -o "$BLD/blake3/blake3_neon.o"
    "$AR" rcs "$PREFIX/lib/libblake3.a" "$BLD/blake3/"*.o
    cp "$B3C/blake3.h" "$PREFIX/include/"
  fi

  # 3. secp256k1
  if [ ! -f "$PREFIX/lib/libsecp256k1.a" ]; then
    echo "--> [$KIND] secp256k1"
    mkdir -p "$BLD/secp256k1"
    local SDIR="$SRC_DIR/secp256k1"
    local SFLAGS="$COMMON_FLAGS -I$SDIR/include -I$SDIR/src -DENABLE_MODULE_EXTRAKEYS=1 -DENABLE_MODULE_SCHNORRSIG=1 -DECMULT_WINDOW_SIZE=15 -DCOMB_BLOCKS=43 -DCOMB_TEETH=6"
    "$CC" $SFLAGS -c "$SDIR/src/secp256k1.c" -o "$BLD/secp256k1/secp256k1.o"
    "$CC" $SFLAGS -c "$SDIR/src/precomputed_ecmult.c" -o "$BLD/secp256k1/precomputed_ecmult.o"
    "$CC" $SFLAGS -c "$SDIR/src/precomputed_ecmult_gen.c" -o "$BLD/secp256k1/precomputed_ecmult_gen.o"
    "$AR" rcs "$PREFIX/lib/libsecp256k1.a" "$BLD/secp256k1/"*.o
    cp "$SDIR/include/"*.h "$PREFIX/include/"
  fi

  # 4. GMP 6.3.0
  if [ ! -f "$PREFIX/lib/libgmp.a" ]; then
    echo "--> [$KIND] gmp"
    rm -rf "$BLD/gmp" && mkdir -p "$BLD/gmp"
    (
      cd "$BLD/gmp"
      "$SRC_DIR/gmp-6.3.0/configure" \
        --host=aarch64-apple-darwin \
        --prefix="$PREFIX" \
        --disable-shared --enable-static --disable-assembly \
        CC="$CC" AR="$AR" RANLIB="$RANLIB" \
        CFLAGS="$COMMON_FLAGS" LDFLAGS="$COMMON_FLAGS" \
        CC_FOR_BUILD="/usr/bin/clang" >/dev/null
      make -j"$NCPU" >/dev/null
      make install >/dev/null
    )
  fi

  # 5. libsodium
  if [ ! -f "$PREFIX/lib/libsodium.a" ]; then
    echo "--> [$KIND] libsodium"
    rm -rf "$BLD/sodium" && mkdir -p "$BLD/sodium"
    (
      cd "$BLD/sodium"
      "$SRC_DIR/libsodium-stable/configure" \
        --host=aarch64-apple-darwin \
        --prefix="$PREFIX" \
        --disable-shared --enable-static --disable-asm \
        CC="$CC" AR="$AR" RANLIB="$RANLIB" \
        CFLAGS="$COMMON_FLAGS" LDFLAGS="$COMMON_FLAGS" >/dev/null
      make -j"$NCPU" >/dev/null
      make install >/dev/null
    )
  fi

  # 6. FreeType 2.13.3
  if [ ! -f "$PREFIX/lib/libfreetype.a" ]; then
    echo "--> [$KIND] freetype"
    rm -rf "$BLD/freetype" && mkdir -p "$BLD/freetype"
    cmake -S "$SRC_DIR/freetype-2.13.3" -B "$BLD/freetype" \
      -DCMAKE_SYSTEM_NAME=iOS \
      -DCMAKE_OSX_SYSROOT="$SDKROOT" \
      -DCMAKE_OSX_ARCHITECTURES=arm64 \
      -DCMAKE_OSX_DEPLOYMENT_TARGET=26.0 \
      -DCMAKE_C_COMPILER="$CC" \
      -DCMAKE_INSTALL_PREFIX="$PREFIX" \
      -DBUILD_SHARED_LIBS=OFF \
      -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_PNG=ON \
      -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON >/dev/null
    cmake --build "$BLD/freetype" -j"$NCPU" >/dev/null
    cmake --install "$BLD/freetype" >/dev/null
  fi

  # 7. HarfBuzz 14.5.1 (amalgamation + hb-gpu!)
  if [ ! -f "$PREFIX/lib/libharfbuzz.a" ]; then
    echo "--> [$KIND] harfbuzz + hb-gpu"
    mkdir -p "$BLD/harfbuzz" "$PREFIX/include/harfbuzz"
    local HB="$SRC_DIR/harfbuzz-14.5.1/src"
    local HBFLAGS="$COMMON_FLAGS -std=c++17 -fno-exceptions -fno-rtti -DHAVE_FREETYPE=1 -DHAVE_PTHREAD=1 -DHAVE_ATEXIT=1 -DHB_NO_FALLBACK_SHAPE=0 -I$HB -I$PREFIX/include/freetype2"
    "$CXX" $HBFLAGS -c "$HB/harfbuzz.cc" -o "$BLD/harfbuzz/harfbuzz.o"
    if [ -f "$HB/hb-gpu.cc" ]; then
      "$CXX" $HBFLAGS -c "$HB/hb-gpu.cc" -o "$BLD/harfbuzz/hb-gpu.o"
      "$AR" rcs "$PREFIX/lib/libharfbuzz.a" "$BLD/harfbuzz/harfbuzz.o" "$BLD/harfbuzz/hb-gpu.o"
    else
      "$AR" rcs "$PREFIX/lib/libharfbuzz.a" "$BLD/harfbuzz/harfbuzz.o"
    fi
    cp "$HB"/hb*.h "$PREFIX/include/harfbuzz/"
  fi

  echo "--> [$KIND] Done!"
}

TARGETS=("${@:-sim device}")
for t in $TARGETS; do
  build_target "$t"
done
echo "ALL iOS DEPS BUILT SUCCESSFULLY."
