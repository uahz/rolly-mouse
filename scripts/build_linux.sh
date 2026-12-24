#!/usr/bin/env bash
# Build Rolly Mouse natively on Linux (static libraylib.a, embedded PNGs).
# Env overrides:
#   RAYLIB_DIR   Path to raylib-5.5 linux_amd64 dir (contains include/ and lib/libraylib.a)
#   BUILD_DIR    Object/binary output dir (default: build_linux)
#   CXX          C++ compiler (default: g++)
#   JOBS         Parallel compile jobs (default: nproc)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

CXX="${CXX:-g++}"
BUILD_DIR="${BUILD_DIR:-$ROOT/build_linux}"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 4)}"

if [ -z "${RAYLIB_DIR:-}" ]; then
  if [ -f "$ROOT/third_party/raylib-5.5_linux_amd64/lib/libraylib.a" ]; then
    RAYLIB_DIR="$ROOT/third_party/raylib-5.5_linux_amd64"
  elif [ -f "/home/user/raylib/raylib-5.5_linux_amd64/lib/libraylib.a" ]; then
    RAYLIB_DIR="/home/user/raylib/raylib-5.5_linux_amd64"
  else
    echo "ERROR: raylib 5.5 not found. Run ./scripts/fetch_raylib.sh linux or set RAYLIB_DIR=/path/to/raylib-5.5_linux_amd64" >&2
    exit 1
  fi
fi

LIBRAYLIB="$RAYLIB_DIR/lib/libraylib.a"
if [ ! -f "$LIBRAYLIB" ] || [ ! -f "$RAYLIB_DIR/include/raylib.h" ]; then
  echo "ERROR: Invalid RAYLIB_DIR=$RAYLIB_DIR (need include/raylib.h and lib/libraylib.a)" >&2
  exit 1
fi

mkdir -p "$BUILD_DIR"
UNITS=(main player level materials textures mesh_builder audio ui sys_input baked_res)
PNGS=(cheese_face cheese_face_n cheese_band cheese_band_n plank plank_n dark_wood rind rind_n icons icons_n fur fur_n)
FLAGS=(-O2 -std=c++17 -Wno-missing-field-initializers -I"$ROOT/src" -I"$RAYLIB_DIR/include")
if [ -n "${EXTRA_CXXFLAGS:-}" ]; then
  # shellcheck disable=SC2206
  FLAGS+=($EXTRA_CXXFLAGS)
fi

echo "== Compiling 10 C++ units with $CXX (-j$JOBS) =="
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

echo "== Embedding baked PNG textures via ld -r -b binary =="
LD_TOOL="${ROLLY_LD:-ld}"
OBJS=()
for u in "${UNITS[@]}"; do OBJS+=("$BUILD_DIR/${u}.o"); done
for n in "${PNGS[@]}"; do
  "$LD_TOOL" -r -b binary "baked_assets/${n}.png" -o "$BUILD_DIR/res_${n}.o"
  OBJS+=("$BUILD_DIR/res_${n}.o")
done

OUT="$BUILD_DIR/rolly_mouse"
echo "== Linking $OUT =="
"$CXX" "${OBJS[@]}" -o "$OUT" "$LIBRAYLIB" -lGL -lm -lpthread -ldl -lrt -lX11
echo "Build OK: $OUT"
