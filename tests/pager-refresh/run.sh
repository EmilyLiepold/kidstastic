#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    printf 'Usage: %s PATH_TO_BUILT_FIRMWARE_CHECKOUT\n' "$0" >&2
    exit 2
fi

tests="$(cd "$(dirname "$0")" && pwd)"
firmware="$(cd "$1" && pwd)"
source="$firmware/src"
display_ui="$firmware/.pio/libdeps/tlora-pager-family/ESP8266 and ESP32 OLED driver for SSD1306 displays/src/OLEDDisplayUi.cpp"
scratch="$(mktemp -d "${TMPDIR:-/tmp}/pager-refresh.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT

flags=(-std=c++17 -O2 -Wall -Wextra -Werror -DPAGER_FAMILY_UI=1)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi

python3 "$tests/extract.py" "$source" "$display_ui" > "$scratch/refresh-methods.inc"
"${CXX:-clang++}" "${flags[@]}" -I "$scratch" -I "$source" "$tests/check.cpp" -o "$scratch/check"
"$scratch/check"
