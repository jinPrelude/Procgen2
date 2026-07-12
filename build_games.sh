#!/usr/bin/env bash
#
# Build all Procgen2 game libraries against a Homebrew SDL3 / SDL3_image on macOS.
#
# Why the extra flags (vs a plain `cmake ..`):
#   * Homebrew installs SDL3_image's header at   <prefix>/include/SDL3_image/SDL_image.h
#     but the game sources include it as         <SDL3/SDL_image.h>
#     -> we add a tiny compat include dir that forwards SDL3/SDL_image.h to the real one.
#   * The games' CMakeLists link the bare name `SDL3_image` (i.e. -lSDL3_image) without
#     adding Homebrew's lib dir to the linker search path
#     -> we pass -L<prefix>/lib so the linker can find libSDL3_image.dylib.
#
# The SDL3 API renames the sources needed (SDL_SetLogPriority, SDL_GetPixelFormatForMasks,
# dropping IMG_Init, and adding SDL_RenderPresent) are committed in the game .cpp files.
#
# Usage:  ./build_games.sh
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD="$ROOT/build"

# Locate Homebrew (SDL3 + cmake)
if command -v brew >/dev/null 2>&1; then
    PREFIX="$(brew --prefix)"
else
    PREFIX="/opt/homebrew"
fi
export PATH="$PREFIX/bin:$PATH"

if ! command -v cmake >/dev/null 2>&1; then
    echo "error: cmake not found. Install with:  brew install cmake sdl3 sdl3_image" >&2
    exit 1
fi

# Compatibility shim so <SDL3/SDL_image.h> resolves to Homebrew's <SDL3_image/SDL_image.h>
COMPAT="$BUILD/sdl_compat"
mkdir -p "$COMPAT/SDL3"
echo '#include <SDL3_image/SDL_image.h>' > "$COMPAT/SDL3/SDL_image.h"

echo ">> Configuring (SDL3 prefix: $PREFIX)"
cmake -S "$ROOT" -B "$BUILD" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$PREFIX" \
    -DCMAKE_CXX_FLAGS="-I$COMPAT" \
    -DCMAKE_SHARED_LINKER_FLAGS="-L$PREFIX/lib"

echo ">> Building all games"
cmake --build "$BUILD" -j"$(sysctl -n hw.ncpu 2>/dev/null || echo 4)"

echo ">> Done. Built libraries:"
find "$BUILD/games" -name '*.dylib' -o -name '*.so' | sort
