#!/usr/bin/env bash
# Build a benchmark executable using GPUI Kit's own locked example dependencies.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
if [[ ${1:-} == --styled-reference ]]; then
    shift
    shrine=$(cd "$here/../../../../.." && pwd)
    kit=${GPUI_KIT_ROOT:-"$shrine/../gpui-kit"}
    revision=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["revision"])' "$here/../../gallery/component-catalog.json")
    scratch="$shrine/.check/petafab-gui/kit-components/styled-$revision"
    if [[ ! -f "$scratch/.upstream" ]]; then
        mkdir -p "$scratch"
        git -C "$kit" archive "$revision" | tar -x -C "$scratch"
        echo "$revision" > "$scratch/.upstream"
    fi
    export CARGO_TARGET_DIR=${CARGO_TARGET_DIR:-"$shrine/.check/gpui-kit-target"}
    if [[ $(rustc --version) == "rustc 1.99."* ]]; then export RUSTC_WRAPPER="$here/rustc-wrapper"; fi
    exec cargo build --locked --release --manifest-path "$scratch/Cargo.toml" -p gpui-component-story "$@"
fi
bin=petafab-kit-input
features=()
if [[ ${1:-} == --reference-presentation ]]; then
    bin=goobase-reference-present
    features=(--features goobase-edit-presentation)
    shift
elif [[ ${1:-} == --reference ]]; then
    bin=goobase-reference
    shift
elif [[ ${1:-} == --presentation ]]; then
    bin=petafab-kit-present
    features=(--features petafab-presentation)
    shift
fi
shrine=$(cd "$here/../../../../.." && pwd)
kit=${GPUI_KIT_ROOT:-"$shrine/../gpui-kit"}
revision=d43226f5a7be968e640e9362e0c6c775a142fed7
scratch=${PETAFAB_KIT_BUILD:-"$shrine/.check/petafab-gui/kit-components/locked-input"}
export CARGO_TARGET_DIR=${CARGO_TARGET_DIR:-"$shrine/.check/gpui-kit-target"}
mkdir -p "$scratch"
if [[ ! -f "$scratch/.upstream" ]] || [[ $(cat "$scratch/.upstream") != "$revision" ]]; then
    git -C "$kit" archive "$revision" | tar -x -C "$scratch"
    echo "$revision" > "$scratch/.upstream"
fi
if [[ $bin == goobase-reference* ]]; then
    examples="$scratch/crates/base/examples"
    cp "$here/goobase-reference.rs" "$examples/native/src/bin/$bin.rs"
    cp "$here/goobase-showcase.rs" "$examples/showcase/goobase_showcase.rs"
    # Make the standalone motion demo constructible inside the comparison window.
    cat "$examples/motion/mod.rs" > "$examples/motion/goobase_motion.rs"
    echo 'pub fn new_reference() -> MotionExample { MotionExample::new() }' >> "$examples/motion/goobase_motion.rs"
    if ! grep -q '^async-channel =' "$examples/native/Cargo.toml"; then
        sed -i '/^\[dependencies\]$/a async-channel = "2"' "$examples/native/Cargo.toml"
        sed -i '/^name = "gpui-base-examples"$/,/^]$/ { /^dependencies = \[$/a\ "async-channel",
        }' "$scratch/Cargo.lock"
    fi
    if ! grep -q '^goobase-edit-presentation =' "$examples/native/Cargo.toml"; then
        sed -i '/^\[features\]$/a goobase-edit-presentation = ["dep:libc", "dep:libloading", "dep:raw-window-handle"]' "$examples/native/Cargo.toml"
        sed -i '/^\[dependencies\]$/a libc = {version = "0.2", optional = true}\nlibloading = {version = "0.8", optional = true}\nraw-window-handle = {workspace = true, optional = true}' "$examples/native/Cargo.toml"
        sed -i '/^name = "gpui-base-examples"$/,/^]$/ { /^ "syntect",$/i\ "libc",\n "libloading",\n "raw-window-handle",
        }' "$scratch/Cargo.lock"
    fi
    cp "$here/reference-edit-trace.rs" "$here/surface-feedback.rs" "$examples/native/src/"
    if [[ $(rustc --version) == "rustc 1.99."* ]]; then export RUSTC_WRAPPER="$here/rustc-wrapper"; fi
    exec cargo build --locked --release --manifest-path "$scratch/Cargo.toml" -p gpui-base-examples --bin "$bin" "${features[@]}" "$@"
fi
fixture="$scratch/examples/input/src/petafab_bench.rs"
cmp -s "$here/main.rs" "$fixture" || cp "$here/main.rs" "$fixture"
presentation="$scratch/examples/input/src/presentation.rs"
cmp -s "$here/presentation.rs" "$presentation" || cp "$here/presentation.rs" "$presentation"
cp "$here/surface-feedback.rs" "$scratch/examples/input/src/"
if ! grep -q 'name = "petafab-kit-input"' "$scratch/examples/input/Cargo.toml"; then
    cat >> "$scratch/examples/input/Cargo.toml" <<'TOML'

[[bin]]
name = "petafab-kit-input"
path = "src/petafab_bench.rs"
TOML
fi
if ! grep -q '^petafab-presentation =' "$scratch/examples/input/Cargo.toml"; then
    sed -i '/^\[features\]$/a petafab-presentation = ["dep:libc", "dep:libloading", "dep:raw-window-handle"]' "$scratch/examples/input/Cargo.toml"
    cat >> "$scratch/examples/input/Cargo.toml" <<'TOML'

[dependencies.libc]
version = "0.2"
optional = true

[dependencies.libloading]
version = "0.8"
optional = true

[dependencies.raw-window-handle]
workspace = true
optional = true

[[bin]]
name = "petafab-kit-present"
path = "src/petafab_present.rs"
required-features = ["petafab-presentation"]
TOML
    # Each instrumentation dependency is already pinned elsewhere in Kit's lock.
    # Add only the new fixture edges; keep Cargo's --locked consistency check.
    sed -i '/^name = "input"$/,/^]$/ { /^ "gpui-kit",$/a\ "libc",\n "libloading",\n "raw-window-handle",
    }' "$scratch/Cargo.lock"
    echo 'include!("petafab_bench.rs");' > "$scratch/examples/input/src/petafab_present.rs"
fi
# Two crates in this lockfile require nightly library methods on rustc 1.99.
if [[ $(rustc --version) == "rustc 1.99."* ]]; then
    export RUSTC_WRAPPER="$here/rustc-wrapper"
fi
cargo build --locked --release --manifest-path "$scratch/Cargo.toml" -p input --bin "$bin" "${features[@]}" "$@"
