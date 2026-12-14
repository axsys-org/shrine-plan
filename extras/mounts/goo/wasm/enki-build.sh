#!/usr/bin/env bash
set -euo pipefail
if (( $# != 1 )); then echo 'Usage: enki-build.sh OUTPUT_DIRECTORY' >&2; exit 2; fi
here=$(cd -- "$(dirname -- "$0")" && pwd)
FOIL_MOUNT=petafab-goo "$here/compile-pin" "$1" checkbox.pin.json petafab_goo/catalog goo_stage/program --factory
install -m644 "$here/"{enki,plan,scroll-scene}.mjs "$here/../../petafab-engine/core.mjs" "$1/"
