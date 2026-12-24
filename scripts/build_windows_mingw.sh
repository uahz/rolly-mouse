#!/usr/bin/env bash
# Build Rolly Mouse Windows x64 single-file static .exe with MinGW-w64.
# Supports both cross-compiling from Linux (default) and running natively inside
# MSYS2 MinGW64 shell (--native).
#
# Env overrides:
#   RAYLIB_DIR   Path to raylib-5.5 win64_mingw-w64 dir (include/ and lib/libraylib.a)
#   BUILD_DIR    Object output dir (default: build_win)
#   OUT_EXE      Final .exe path (default: dist/奶酪轮上的小鼠.exe)
#   JOBS         Parallel compile jobs (default: nproc)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

NATIVE=0
for a in "$@"; do
  case "$a" in
    --native) NATIVE=1 ;;
    *) echo "Unknown arg: $a" >&2; exit 2 ;;
  esac
done

if [ "$NATIVE" -eq 1 ]; then
  CXX="${CXX:-g++}"
  LD_TOOL="ld"
  WINDRES_TOOL="windres"
else
  CROSS="${CROSS_COMPILE:-x86_64-w64-mingw32-}"
  CXX="${MINGW_CXX:-${CROSS}g++}"
  LD_TOOL="${CROSS}ld"
  WINDRES_TOOL="${CROSS}windres"
fi
DEFAULT_RAYLIB="$ROOT/third_party/raylib-5.5_win64_mingw-w64"

BUILD_DIR="${BUILD_DIR:-$ROOT/build_win}"
OUT_EXE="${OUT_EXE:-$ROOT/dist/奶酪轮上的小鼠.exe}"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 4)}"
RAYLIB_DIR="${RAYLIB_DIR:-$DEFAULT_RAYLIB}"

LIBRAYLIB="$RAYLIB_DIR/lib/libraylib.a"
if [ ! -f "$LIBRAYLIB" ] || [ ! -f "$RAYLIB_DIR/include/raylib.h" ]; then
  echo "ERROR: Invalid RAYLIB_DIR=$RAYLIB_DIR (need include/raylib.h and lib/libraylib.a)" >&2
  echo "Run ./scripts/fetch_raylib.sh windows or set RAYLIB_DIR." >&2
  exit 1
fi

mkdir -p "$BUILD_DIR" "$(dirname "$OUT_EXE")"
UNITS=(main player level materials textures mesh_builder audio ui sys_input baked_res)
PNGS=(cheese_face cheese_face_n cheese_band cheese_band_n plank plank_n dark_wood rind rind_n icons icons_n fur fur_n)
FLAGS=(-O2 -std=c++17 -Wno-missing-field-initializers -I"$ROOT/src" -I"$RAYLIB_DIR/include")
if [ -n "${EXTRA_CXXFLAGS:-}" ]; then
  # shellcheck disable=SC2206
  FLAGS+=($EXTRA_CXXFLAGS)
fi

echo "== Compiling 10 Windows C++ units with $CXX (-j$JOBS) =="
pids=()
for u in "${UNITS[@]}"; do
  "$CXX" "${FLAGS[@]}" -c "src/${u}.cpp" -o "$BUILD_DIR/${u}.o" &
  pids+=($!)
  if [ "${#pids[@]}" -ge "$JOBS" ]; then
    for p in "${pids[@]}"; do wait "$p"; done
    pids=()
  fi
done
for p in "${pids[@]}"; do wait "$p"; done

echo "== Embedding baked PNG textures via $LD_TOOL -r -b binary =="
OBJS=()
for u in "${UNITS[@]}"; do OBJS+=("$BUILD_DIR/${u}.o"); done
for n in "${PNGS[@]}"; do
  "$LD_TOOL" -r -b binary "baked_assets/${n}.png" -o "$BUILD_DIR/res_${n}.o"
  OBJS+=("$BUILD_DIR/res_${n}.o")
done

echo "== Compiling Windows icon resource =="
"$WINDRES_TOOL" icon.rc -O coff -o "$BUILD_DIR/icon_res.o"
OBJS+=("$BUILD_DIR/icon_res.o")

echo "== Linking static Windows executable $OUT_EXE =="
"$CXX" -mwindows -static -static-libgcc -static-libstdc++ "${OBJS[@]}" -o "$OUT_EXE" \
  "$LIBRAYLIB" -lopengl32 -lgdi32 -lwinmm -limm32 -luser32 -lkernel32 -lshell32
echo "Build OK: $OUT_EXE ($(stat -c%s "$OUT_EXE" 2>/dev/null || wc -c < "$OUT_EXE") bytes)"
