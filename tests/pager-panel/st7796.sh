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
compile_flags=(-O2 -ffunction-sections -fdata-sections -I "$scratch" -I "$lib" -I "$fw/src")
cxx_flags=(-std=c++17)
link_flags=()
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    compile_flags+=(-isysroot "$sdk")
    cxx_flags+=(-isystem "$sdk/usr/include/c++/v1")
    link_flags+=(-Wl,-dead_strip)
else
    link_flags+=(-Wl,--gc-sections)
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    compile_flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
fi
if [[ "${1:-}" == --reference ]]; then
    cxx_flags+=(-DPAGER_PANEL_REFERENCE)
    shift
fi
# The Linux sanitizer build retains font descriptors which reference these C tables.
font_sources=("$lib/lgfx/Fonts/IPA/lgfx_font_japan.c" "$lib/lgfx/Fonts/efont"/lgfx_efont_{cn,ja,kr,tw}.c)
font_objects=()
for font in "${font_sources[@]}"; do
    object="$scratch/${font##*/}.o"
    "${CC:-clang}" "${compile_flags[@]}" -c "$font" -o "$object"
    font_objects+=("$object")
done
"${CXX:-clang++}" "${compile_flags[@]}" "${cxx_flags[@]}" "${link_flags[@]}" "$here/st7796.cpp" "$v1/LGFXBase.cpp" "$v1/panel/Panel_Device.cpp" "$v1/panel/Panel_LCD.cpp" \
    "$v1/misc/pixelcopy.cpp" "$v1/misc/common_function.cpp" "$v1/lgfx_fonts.cpp" "${font_objects[@]}" -o "$scratch/panel"
"$scratch/panel" "$@"
