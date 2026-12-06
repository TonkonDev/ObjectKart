#!/usr/bin/env bash
# Builds the WebAssembly/WebGL2 port into a static site.
#
# Requirements: an active Emscripten SDK on PATH (`em++`), or EMCC pointing at
# one, e.g. EMCC=/d/emsdk/upstream/emscripten/em++.
#
#   Platforms/Web/build_web.sh              # writes docs/ (the GitHub Pages root)
#   OUT_DIR=out/web Platforms/Web/build_web.sh
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"

# The C++ driver, so the C++ runtime (exceptions, operator new/delete) is linked.
EMCC="${EMCC:-em++}"
OUT_DIR="${OUT_DIR:-docs}"

mkdir -p "$OUT_DIR"

ENGINE_SOURCES=$(find Engine -name '*.cpp' | sort)
GAME_SOURCES=$(find Game -name '*.cpp' | sort)
# main_pc.cpp owns the desktop entry point; the web build has its own.
PLATFORM_SOURCES=$(find Platforms/PC -name '*.cpp' ! -name 'main_pc.cpp' | sort)

# shellcheck disable=SC2086
"$EMCC" -std=c++17 -O2 \
    -IEngine -Ithird_party -IPlatforms/PC -IPlatforms/Web -I. \
    $ENGINE_SOURCES $GAME_SOURCES $PLATFORM_SOURCES Platforms/Web/main_web.cpp \
    -sUSE_SDL=2 \
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
    -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=67108864 -sSTACK_SIZE=8388608 \
    -sEXPORTED_FUNCTIONS='["_main","_ok_touch_button","_ok_touch_steer","_ok_touch_clear"]' \
    -sENVIRONMENT=web \
    --preload-file "Content@Content" \
    --shell-file Platforms/Web/shell.html \
    -o "$OUT_DIR/index.html"

# GitHub Pages would otherwise run the build through Jekyll and drop the
# binary payloads.
touch "$OUT_DIR/.nojekyll"
echo "web build written to $OUT_DIR"