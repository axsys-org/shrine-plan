#!/bin/sh
# Start the Precinct world: a loopback-only Shrine with the MCP mount.
# A checkout whose x/eden has --world keeps the world in run/world and resumes it.
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO=${SHRINE_ROOT:-$(CDPATH= cd -- "$HERE/../../.." && pwd)}
PORT=${PRECINCT_PORT:-8150}

if [ "$(uname -s)" != Darwin ]; then
  echo 'This launcher needs macOS for its loopback bind adapter.' >&2
  exit 1
fi
if [ "${_PRECINCT_ENV:-}" != "$REPO" ]; then
  command -v nix >/dev/null 2>&1 || { echo 'Put Nix on PATH first.' >&2; exit 1; }
  exec nix --extra-experimental-features 'nix-command flakes' develop \
    --no-update-lock-file "$REPO#eden" --command \
    env _PRECINCT_ENV="$REPO" SHRINE_ROOT="$REPO" PRECINCT_PORT="$PORT" sh "$HERE/start_world.sh"
fi
if lsof -nP -iTCP:"$PORT" -sTCP:LISTEN >/dev/null 2>&1; then
  echo "Port $PORT already has a listener. Inspect it before starting another world." >&2
  exit 1
fi
RUNTIME=${WISP:-$(command -v wisp)}
[ -x "$RUNTIME" ] || { echo 'WISP must name an executable runtime.' >&2; exit 1; }
mkdir -p "$HERE/run"
clang -dynamiclib -o "$HERE/run/loopback_bind.dylib" "$HERE/loopback_bind.c"
KEEP=''
if grep -q -- "'--world'" "$REPO/x/eden"; then KEEP="--world $HERE/run/world"; fi
# Listen takes only a port; the adapter confines it to 127.0.0.1.
exec env _EDEN_NIX_ROOT="$REPO" WISP="$RUNTIME" PRECINCT_PORT="$PORT" \
  DYLD_INSERT_LIBRARIES="$HERE/run/loopback_bind.dylib" \
  python3 "$REPO/x/eden" --mount mcp --port "$PORT" $KEEP
