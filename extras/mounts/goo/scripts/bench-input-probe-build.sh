#!/usr/bin/env bash
# Build the test-only probe. Set WLR_SCREENCOPY_XML when wlr-protocols lives elsewhere.
set -euo pipefail
here=$(dirname "$(realpath "$0")")
out=${1:?Usage: bench-input-probe-build.sh OUTPUT_BINARY [PRESENTATION_TRACE_SO [MOTION_FRAME_SO]]}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
generate() {
    wayland-scanner client-header "$2" "$work/$1.h"
    wayland-scanner private-code "$2" "$work/$1.c"
}
if [[ $out == --scroll ]]; then
    protocols=$(pkg-config --variable=pkgdatadir wayland-protocols)
    generate presentation-time "$protocols/stable/presentation-time/presentation-time.xml"
    cc -std=c17 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -I"$work" -shared -fPIC \
        "$here/bench-scroll.c" "$work/presentation-time.c" \
        $(pkg-config --libs --cflags wayland-client sdl3) -o "${2:?Expected scroll probe output path}"
    exit
fi
screen=${WLR_SCREENCOPY_XML:-}
if [[ -z "$screen" ]]; then
    for xml in /usr/share/wlr-protocols/unstable/wlr-screencopy-unstable-v1.xml \
        "${CARGO_HOME:-$HOME/.cargo}"/registry/src/*/wayland-protocols-wlr-*/wlr-protocols/unstable/wlr-screencopy-unstable-v1.xml; do
        if [[ -f "$xml" ]]; then screen=$xml; break; fi
    done
fi
: "${screen:?Set WLR_SCREENCOPY_XML to the wlr-protocols screencopy XML}"
generate screencopy "$screen"
generate pointer "${WLR_VIRTUAL_POINTER_XML:-$(dirname "$screen")/wlr-virtual-pointer-unstable-v1.xml}"
# Unmodified MIT-licensed protocol from atx/wtype, protocol/virtual-keyboard-unstable-v1.xml.
generate keyboard "$here/bench-input-probe-virtual-keyboard.xml"
cc -std=c17 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -I"$work" \
    "$here/bench-input-probe.c" "$work/screencopy.c" "$work/keyboard.c" "$work/pointer.c" \
    $(pkg-config --cflags --libs wayland-client xkbcommon) -o "$out"
if [[ -n ${2:-} ]]; then
    protocols=$(pkg-config --variable=pkgdatadir wayland-protocols)
    generate presentation-time "$protocols/stable/presentation-time/presentation-time.xml"
    cc -std=c17 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -I"$work" -shared -fPIC \
        "$here/bench-presentation-trace.c" "$work/presentation-time.c" \
        $(pkg-config --cflags --libs wayland-client) -o "$2"
fi
# Optional third output instruments native submits and SDL input consumption.
if [[ -n ${3:-} ]]; then
    : "${2:?Building the motion hook also requires the presentation trace output}"
    include_flags=()
    if [[ -n ${VULKAN_INCLUDE_DIR:-} ]]; then include_flags+=(-I"$VULKAN_INCLUDE_DIR"); fi
    cc -std=gnu17 -O2 -Wall -Wextra -Werror -shared -fPIC "${include_flags[@]}" \
        "$here/bench-motion-frame.c" "$(realpath "$2")" \
        $(pkg-config --cflags --libs sdl3 vulkan) -ldl -o "$3"
fi
