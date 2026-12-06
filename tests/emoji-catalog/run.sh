#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    printf 'Usage: %s PATH_TO_BUILT_FIRMWARE_CHECKOUT\n' "$0" >&2
    exit 2
fi

tests="$(cd "$(dirname "$0")/.." && pwd)"
firmware="$(cd "$1" && pwd)"
font_include="$firmware/.pio/libdeps/tlora-pager-family/ESP8266 and ESP32 OLED driver for SSD1306 displays/src"
if [[ ! -f "$font_include/OLEDDisplayFonts.h" ]]; then
    printf 'Build the tlora-pager-family target before running the emoji catalog checks.\n' >&2
    exit 2
fi

scratch="$(mktemp -d "${TMPDIR:-/tmp}/family-pager-emoji.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT
flags=(-std=c++17 -O2 -Wall -Wextra -Werror -DPAGER_FAMILY_UI=1 -DHAS_SCREEN=1 -DST7796_CS=0 -DPROGMEM= -include cstdint)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi

source="$firmware/src"
"${CXX:-clang++}" "${flags[@]}" -I "$tests/chat/include" -I "$source" -I "$font_include" \
    "$source/graphics/PagerFamilyEmoji.cpp" "$source/graphics/EmoteRenderer.cpp" "$source/graphics/emotes.cpp" \
    "$tests/emoji-catalog/check.cpp" -o "$scratch/check"
"$scratch/check"
