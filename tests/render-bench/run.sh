#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
    echo "Usage: $0 /path/to/firmware-checkout [frames-per-sample]" >&2
    exit 2
fi
here="$(cd "$(dirname "$0")" && pwd)"
firmware="$(cd "$1" && pwd)"
mocks="$(cd "$here/../chat/include" && pwd)"
source_dir="$firmware/src"
fonts="$firmware/.pio/libdeps/tlora-pager-family/ESP8266 and ESP32 OLED driver for SSD1306 displays/src"
scratch="$(mktemp -d "${TMPDIR:-/tmp}/pager-render-bench.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT
flags=(-std=c++17 -O2 -Wall -Wextra -Werror -DPAGER_FAMILY_UI=1 -DHAS_SCREEN=1 -DST7796_CS=0 -DPROGMEM= -include cstdint)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
"${CXX:-clang++}" "${flags[@]}" -I "$mocks" -I "$source_dir" -I "$fonts" \
    "$source_dir/graphics/PagerFamilyChatView.cpp" "$source_dir/graphics/PagerFamilyEmoji.cpp" \
    "$source_dir/graphics/EmoteRenderer.cpp" "$source_dir/graphics/emotes.cpp" \
    "$fonts/OLEDDisplayFonts.cpp" "$here/bench.cpp" -o "$scratch/bench"
"$scratch/bench" "${2:-1500}"
