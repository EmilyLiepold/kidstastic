#!/usr/bin/env bash
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
fw="$(cd "${1:?Expected firmware checkout}" && pwd)"
shift
scratch="$(mktemp -d)"
trap 'rm -rf -- "$scratch"' EXIT
lib="$fw/.pio/libdeps/tlora-pager-family/LovyanGFX/src"
v1="$lib/lgfx/v1"
# Use the library's host memory/stdio port. No SDL window or runtime is involved.
mkdir "$scratch/SDL2"
echo '#define SDL_h_' > "$scratch/SDL2/SDL.h"
touch "$scratch/SDL2/SDL_main.h"
flags=(-std=c++17 -O2 -ffunction-sections -fdata-sections -I "$scratch" -I "$lib" -I "$fw/src")
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1" -Wl,-dead_strip)
else
    flags+=(-Wl,--gc-sections)
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
fi
if [[ "${1:-}" == --reference ]]; then
    flags+=(-DPAGER_PANEL_REFERENCE)
    shift
fi
"${CXX:-clang++}" "${flags[@]}" "$here/st7796.cpp" "$v1/LGFXBase.cpp" "$v1/panel/Panel_Device.cpp" "$v1/panel/Panel_LCD.cpp" \
    "$v1/misc/pixelcopy.cpp" "$v1/misc/common_function.cpp" "$v1/lgfx_fonts.cpp" -o "$scratch/panel"
"$scratch/panel" "$@"
