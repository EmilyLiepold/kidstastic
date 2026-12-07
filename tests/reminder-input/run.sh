#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    printf 'Usage: %s PATH_TO_BUILT_FIRMWARE_CHECKOUT\n' "$0" >&2
    exit 2
fi

tests="$(cd "$(dirname "$0")" && pwd)"
firmware="$(cd "$1" && pwd)"
source="$firmware/src"
rotary="$firmware/.pio/libdeps/tlora-pager-family/Rotary/src"
scratch="$(mktemp -d "${TMPDIR:-/tmp}/family-reminder-input.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT

flags=(-std=c++17 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -funsigned-char)
flags+=(-DT_LORA_PAGER -DARCH_ESP32 -DHAS_FREE_RTOS -DENABLE_ROTARY_PULLUP -DENABLE_BUTTON_PULLUP -DROTARY_BUXTRONICS)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi

# Compile the production queue producer against a deterministic FreeRTOS queue and main-loop semaphore.
sed -n '/^void InputBroker::queueInputEvent(/,/^}/p' "$source/input/InputBroker.cpp" > "$scratch/queue-event.inc"
for variant in family stock; do
    variant_flags=()
    if [[ "$variant" == family ]]; then
        variant_flags+=(-DPAGER_FAMILY_UI=1)
    fi
    "${CXX:-clang++}" "${flags[@]}" "${variant_flags[@]}" -I "$tests/include" -I "$source" -I "$rotary" -I "$scratch" \
        "$source/input/RotaryEncoderImpl.cpp" "$source/mesh/Throttle.cpp" "$rotary/RotaryEncoder.cpp" \
        "$tests/check.cpp" -o "$scratch/wheel-$variant"
    "$scratch/wheel-$variant"
done
