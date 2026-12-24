#!/usr/bin/env bash
# Download official raylib 5.5 prebuilt static libraries into third_party/.
# Usage:
#   ./scripts/fetch_raylib.sh            # download both Windows & Linux packages
#   ./scripts/fetch_raylib.sh windows    # Windows win64_mingw-w64 only
#   ./scripts/fetch_raylib.sh linux      # Linux linux_amd64 only
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="$ROOT/third_party"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$DEST"

WHAT="${1:-all}"

download_linux() {
  local url="https://github.com/raysan5/raylib/releases/download/5.5/raylib-5.5_linux_amd64.tar.gz"
  local out="$DEST/raylib-5.5_linux_amd64"
  if [ -f "$out/lib/libraylib.a" ]; then echo "Already present: $out"; return; fi
  echo "Downloading raylib 5.5 Linux ..."
  curl -fL --retry 3 -o "$TMP/linux.tar.gz" "$url"
  mkdir -p "$DEST/_unpack_linux"
  tar -xzf "$TMP/linux.tar.gz" -C "$DEST/_unpack_linux"
  rm -rf "$out"
  mv "$DEST/_unpack_linux/raylib-5.5_linux_amd64" "$out"
  rm -rf "$DEST/_unpack_linux"
  echo "OK: $out"
}

download_windows() {
  local url="https://github.com/raysan5/raylib/releases/download/5.5/raylib-5.5_win64_mingw-w64.zip"
  local out="$DEST/raylib-5.5_win64_mingw-w64"
  if [ -f "$out/lib/libraylib.a" ]; then echo "Already present: $out"; return; fi
  echo "Downloading raylib 5.5 Windows ..."
  curl -fL --retry 3 -o "$TMP/win.zip" "$url"
  python3 - "$TMP/win.zip" "$DEST" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    z.extractall(sys.argv[2])
PY
  [ -f "$out/lib/libraylib.a" ] || { echo "ERROR: unexpected zip layout for Windows raylib"; exit 1; }
  echo "OK: $out"
}

case "$WHAT" in
  all)     download_linux; download_windows ;;
  linux)   download_linux ;;
  windows) download_windows ;;
  *) echo "Usage: $0 [all|linux|windows]" >&2; exit 2 ;;
esac
