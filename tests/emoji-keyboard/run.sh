#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    printf 'Usage: %s PATH_TO_FIRMWARE_CHECKOUT\n' "$0" >&2
    exit 2
fi

tests="$(cd "$(dirname "$0")" && pwd)"
source="$(cd "$1" && pwd)/src"
scratch="$(mktemp -d "${TMPDIR:-/tmp}/family-emoji-keyboard.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT

# Xtensa ESP32-S3 uses unsigned plain char for keyboard bytes.
flags=(-std=c++17 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -funsigned-char -DT_LORA_PAGER)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi

sources=("$source/input/TCA8418KeyboardBase.cpp" "$source/input/TLoraPagerKeyboard.cpp" "$source/input/kbI2cBase.cpp")
for variant in family stock; do
    variant_flags=()
    if [[ "$variant" == family ]]; then
        variant_flags+=(-DPAGER_FAMILY_UI=1)
    fi
    "${CXX:-clang++}" "${flags[@]}" "${variant_flags[@]}" -I "$tests/include" -I "$source" \
        "${sources[@]}" "$tests/check.cpp" -o "$scratch/check-$variant"
    "$scratch/check-$variant"
done
