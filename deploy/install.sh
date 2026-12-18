#!/usr/bin/env bash
# Idempotent Shrine release verifier and installer.
# Installs an immutable verified release under /opt/shrine/releases/<digest>
# and atomically updates /opt/shrine/current. NEVER modifies /var/lib/shrine.
set -euo pipefail

ARCHIVE=""
EXPECTED_SHA256=""
PUBKEY_FILE=""
INSTALL_ROOT="/opt/shrine"
SKIP_SYSTEMD="0"

usage() {
  cat <<'EOF'
Usage: install.sh --archive FILE --sha256 HEX [--pubkey FILE] [--install-root DIR] [--skip-systemd]
EOF
}

while [ $# -gt 0 ]; do
  case "$1" in
    --archive) ARCHIVE="$2"; shift 2 ;;
    --sha256) EXPECTED_SHA256="${2#sha256:}"; shift 2 ;;
    --pubkey) PUBKEY_FILE="$2"; shift 2 ;;
    --install-root) INSTALL_ROOT="$2"; shift 2 ;;
    --skip-systemd) SKIP_SYSTEMD="1"; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown arg: $1" >&2; usage; exit 2 ;;
  esac
done

if [ -z "$ARCHIVE" ] || [ -z "$EXPECTED_SHA256" ]; then
  echo "install.sh: --archive and --sha256 are required" >&2
  exit 2
fi
if [ ! -f "$ARCHIVE" ]; then
  echo "install.sh: archive not found: $ARCHIVE" >&2
  exit 1
fi

# 1. Verify archive digest BEFORE extracting anything.
if command -v sha256sum >/dev/null 2>&1; then
  ACTUAL_SHA256="$(sha256sum "$ARCHIVE" | awk '{print $1}')"
else
  ACTUAL_SHA256="$(shasum -a 256 "$ARCHIVE" | awk '{print $1}')"
fi

if [ "$ACTUAL_SHA256" != "$EXPECTED_SHA256" ]; then
  echo "install.sh: SHA-256 mismatch! expected=$EXPECTED_SHA256 actual=$ACTUAL_SHA256" >&2
  exit 1
fi

STAGE_DIR="$(mktemp -d "${TMPDIR:-/tmp}/shrine-install.XXXXXX")"
trap 'rm -rf "$STAGE_DIR"' EXIT

case "$ARCHIVE" in
  *.tar.zst) zstd -d -c "$ARCHIVE" | tar -xf - -C "$STAGE_DIR" ;;
  *.tar.gz|*.tgz) tar -xzf "$ARCHIVE" -C "$STAGE_DIR" ;;
  *.tar) tar -xf "$ARCHIVE" -C "$STAGE_DIR" ;;
  *) echo "install.sh: unsupported archive extension: $ARCHIVE" >&2; exit 2 ;;
esac

MANIFEST="$STAGE_DIR/manifest.json"
if [ ! -f "$MANIFEST" ]; then
  echo "install.sh: missing manifest.json in archive" >&2
  exit 1
fi

# 2. Verify Ed25519 signature over manifest.json against independently pinned pubkey.
if [ -n "$PUBKEY_FILE" ]; then
  if [ ! -f "$STAGE_DIR/manifest.sig" ]; then
    echo "install.sh: --pubkey provided but archive lacks manifest.sig" >&2
    exit 1
  fi
  openssl pkeyutl -verify -pubin -inkey "$PUBKEY_FILE" \
    -rawin -in "$MANIFEST" -sigfile "$STAGE_DIR/manifest.sig" >/dev/null
fi

# 3. Validate manifest per-file digests and target compatibility before installing.
RELEASE_ID="$(python3 - "$STAGE_DIR" <<'PY'
import hashlib, json, platform, sys
from pathlib import Path

root = Path(sys.argv[1])
manifest = json.loads((root / 'manifest.json').read_text())
if manifest.get('schema_version') != 1:
    raise SystemExit('Unsupported manifest schema_version')

target = manifest.get('target', {})
cur_os = platform.system().lower()
cur_arch = platform.machine().lower()
arch_map = {'amd64': 'x86_64', 'x86_64': 'x86_64', 'arm64': 'aarch64', 'aarch64': 'aarch64'}
if target.get('os') and target['os'] != cur_os:
    raise SystemExit(f"Target OS mismatch: release={target['os']} host={cur_os}")
if target.get('arch') and arch_map.get(target['arch'], target['arch']) != arch_map.get(cur_arch, cur_arch):
    raise SystemExit(f"Target arch mismatch: release={target['arch']} host={cur_arch}")

for rel, expected in manifest.get('files', {}).items():
    p = root / rel
    if not p.is_file():
        raise SystemExit(f'Missing file listed in manifest: {rel}')
    h = hashlib.sha256(p.read_bytes()).hexdigest()
    if f'sha256:{h}' != expected:
        raise SystemExit(f'File digest mismatch for {rel}: expected={expected} actual=sha256:{h}')

print(manifest['release_id'])
PY
)"

DIGEST_DIR="${RELEASE_ID#sha256:}"
TARGET_DIR="$INSTALL_ROOT/releases/$DIGEST_DIR"
mkdir -p "$INSTALL_ROOT/releases"

if [ -d "$TARGET_DIR" ]; then
  echo "install.sh: release $RELEASE_ID already installed at $TARGET_DIR (idempotent)"
else
  TMP_DEST="$INSTALL_ROOT/releases/.staging-$DIGEST_DIR-$$"
  rm -rf "$TMP_DEST"
  mv "$STAGE_DIR" "$TMP_DEST"
  chmod -R a+rX "$TMP_DEST"
  chmod 0755 "$TMP_DEST"/bin/* 2>/dev/null || true
  mv "$TMP_DEST" "$TARGET_DIR"
fi

# Atomically update current symlink via POSIX rename(2) (works on Linux & macOS)
python3 - "$TARGET_DIR" "$INSTALL_ROOT/current" <<'PY'
import os, sys
from pathlib import Path
target, link = sys.argv[1], Path(sys.argv[2])
tmp = link.with_name(link.name + f'.tmp.{os.getpid()}')
tmp.unlink(missing_ok=True)
os.symlink(target, tmp)
os.replace(tmp, link)
PY

if [ "$SKIP_SYSTEMD" = "0" ] && [ -d /etc/systemd/system ] && [ -f "$TARGET_DIR/systemd/shrine@.service" ]; then
  cp "$TARGET_DIR/systemd/shrine@.service" /etc/systemd/system/shrine@.service
  chmod 0644 /etc/systemd/system/shrine@.service
  systemctl daemon-reload || true
fi

echo "Installed Shrine release $RELEASE_ID -> $TARGET_DIR"
