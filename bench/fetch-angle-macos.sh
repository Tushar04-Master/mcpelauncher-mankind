#!/usr/bin/env bash
# Provision the ANGLE frameworks required by the macOS development build.
# The pinned DMG is the upstream minecraft-linux/macOS release, not a local app.
set -euo pipefail

if [[ "$(uname)" != "Darwin" ]]; then
  echo "error: this script only provisions macOS ANGLE frameworks" >&2
  exit 2
fi

RELEASE="v1.8.5"
DMG_URL="https://github.com/minecraft-linux/macos-builder/releases/download/${RELEASE}/Minecraft.Bedrock.Launcher.dmg"
DMG_SHA256="1faa08ed77f998a4c049b597300525761c5543209de5e51199ab32aa611197f4"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-cmake-build-release}"
ARCHS="${REQUIRED_ARCHS:-}"
SOURCE_DIR="${ANGLE_SOURCE_DIR:-}"
FORCE=0

usage() {
  cat <<'EOF'
Usage: bench/fetch-angle-macos.sh [options]

Options:
  --build-dir DIR  Build directory to receive Frameworks/ (default: cmake-build-release)
  --archs LIST     Required architectures, separated by spaces/semicolons (default: uname -m)
  --source-dir DIR Copy from an existing Contents/Frameworks directory (offline fallback)
  --force          Replace already-provisioned files
  -h, --help       Show this help

Environment equivalents: BUILD_DIR, REQUIRED_ARCHS, ANGLE_SOURCE_DIR.
Downloads are cached under ANGLE_CACHE_DIR, or ~/.cache/mcpelauncher-mankind/angle/.
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --build-dir) BUILD_DIR="$2"; shift 2 ;;
    --archs) ARCHS="$2"; shift 2 ;;
    --source-dir) SOURCE_DIR="$2"; shift 2 ;;
    --force) FORCE=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "error: unknown option: $1" >&2; usage >&2; exit 2 ;;
  esac
done

if [[ "$BUILD_DIR" != /* ]]; then
  BUILD_DIR="$REPO_ROOT/$BUILD_DIR"
fi
if [[ -n "$SOURCE_DIR" && "$SOURCE_DIR" != /* ]]; then
  SOURCE_DIR="$REPO_ROOT/$SOURCE_DIR"
fi
if [[ -z "$ARCHS" ]]; then
  ARCHS="$(uname -m)"
fi
# CMake lists use semicolons; also accept commas and whitespace.
ARCHS="$(printf '%s' "$ARCHS" | tr ';,' '  ')"

FRAMEWORKS_DIR="$BUILD_DIR/Frameworks"
REQUIRED_FILES=(
  libEGL.dylib
  libGLESv2.dylib
  mvk-angle/libEGL.dylib
  mvk-angle/libGLESv2.dylib
  mvk-angle/libMoltenVK.dylib
  mvk-angle/MoltenVK_icd.json
)

sha256() {
  shasum -a 256 "$1" | awk '{print $1}'
}

# Validate all required files and every requested architecture in each dylib.
validate_tree() {
  local root="$1"
  local relative info arch
  for relative in "${REQUIRED_FILES[@]}"; do
    if [[ ! -f "$root/$relative" ]]; then
      return 1
    fi
    if [[ "$relative" == *.dylib ]]; then
      info="$(lipo -archs "$root/$relative" 2>/dev/null)" || return 1
      for arch in $ARCHS; do
        if [[ "$info" != *"$arch"* ]]; then
          echo "error: $root/$relative does not contain required architecture $arch" >&2
          return 1
        fi
      done
    fi
  done
}

if [[ "$FORCE" == 0 ]] && validate_tree "$FRAMEWORKS_DIR" 2>/dev/null; then
  echo "ANGLE frameworks already provisioned for $ARCHS: $FRAMEWORKS_DIR"
  exit 0
fi

MOUNT_DIR=""
DOWNLOADING=""
cleanup() {
  if [[ -n "$MOUNT_DIR" ]]; then
    hdiutil detach "$MOUNT_DIR" -quiet >/dev/null 2>&1 || true
    rmdir "$MOUNT_DIR" >/dev/null 2>&1 || true
  fi
  if [[ -n "$DOWNLOADING" ]]; then
    rm -f "$DOWNLOADING"
  fi
}
trap cleanup EXIT

if [[ -z "$SOURCE_DIR" ]]; then
  CACHE_DIR="${ANGLE_CACHE_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/mcpelauncher-mankind/angle}/macos-${RELEASE}"
  DMG="$CACHE_DIR/Minecraft.Bedrock.Launcher.dmg"
  mkdir -p "$CACHE_DIR"

  if [[ -f "$DMG" && "$(sha256 "$DMG")" != "$DMG_SHA256" ]]; then
    echo "Cached DMG failed SHA-256 verification; downloading it again: $DMG"
    rm -f "$DMG"
  fi
  if [[ ! -f "$DMG" ]]; then
    DOWNLOADING="$DMG.download.$$"
    echo "Downloading upstream ANGLE source: $DMG_URL"
    curl -fL --retry 3 --output "$DOWNLOADING" "$DMG_URL"
    if [[ "$(sha256 "$DOWNLOADING")" != "$DMG_SHA256" ]]; then
      echo "error: downloaded DMG SHA-256 does not match $DMG_SHA256" >&2
      exit 1
    fi
    mv "$DOWNLOADING" "$DMG"
    DOWNLOADING=""
  fi

  MOUNT_DIR="$(mktemp -d "${TMPDIR:-/tmp}/mankind-angle-mount.XXXXXX")"
  hdiutil attach -readonly -nobrowse -mountpoint "$MOUNT_DIR" "$DMG" >/dev/null
  SOURCE_DIR="$MOUNT_DIR/Minecraft Bedrock Launcher.app/Contents/Frameworks"
  if [[ ! -d "$SOURCE_DIR" ]]; then
    SOURCE_DIR="$(find "$MOUNT_DIR" -type d -path '*/Contents/Frameworks' -print -quit)"
  fi
fi

if [[ -z "$SOURCE_DIR" || ! -d "$SOURCE_DIR" ]]; then
  echo "error: ANGLE Contents/Frameworks directory not found" >&2
  exit 1
fi
if ! validate_tree "$SOURCE_DIR"; then
  echo "error: ANGLE source is incomplete or lacks an architecture required by this build: $SOURCE_DIR" >&2
  exit 1
fi

echo "ANGLE source: $SOURCE_DIR"
echo "ANGLE destination: $FRAMEWORKS_DIR"
mkdir -p "$FRAMEWORKS_DIR/mvk-angle"
for relative in "${REQUIRED_FILES[@]}"; do
  cp -f "$SOURCE_DIR/$relative" "$FRAMEWORKS_DIR/$relative"
  echo "provisioned: $FRAMEWORKS_DIR/$relative"
done
validate_tree "$FRAMEWORKS_DIR"

{
  echo "upstream_release: $RELEASE"
  echo "dmg_url: $DMG_URL"
  echo "dmg_sha256: $DMG_SHA256"
  echo "source_dir: $SOURCE_DIR"
  echo "architectures: $ARCHS"
  for relative in "${REQUIRED_FILES[@]}"; do
    printf '%s  %s\n' "$(sha256 "$FRAMEWORKS_DIR/$relative")" "$relative"
  done
} > "$FRAMEWORKS_DIR/ANGLE_SOURCE.txt"
