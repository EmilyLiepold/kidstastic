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
fsm="$firmware/.pio/libdeps/tlora-pager-family/arduino-fsm"
scratch="$(mktemp -d "${TMPDIR:-/tmp}/family-reminder-input.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT

flags=(-std=c++17 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -funsigned-char)
flags+=(-DT_LORA_PAGER -DARCH_ESP32 -DROTARY_PRESS=7 -DARDUINO=10800 -DHAS_SCREEN=1 -DHAS_FREE_RTOS -DENABLE_ROTARY_PULLUP -DENABLE_BUTTON_PULLUP -DROTARY_BUXTRONICS)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi

# Compile the production queue producer against a deterministic FreeRTOS queue and main-loop semaphore.
sed -n -e '/^void InputBroker::queueInputEvent(/,/^}/p' -e '/^int InputBroker::handleInputEvent(/,/^}/p' \
    -e '/^bool InputBroker::wakeForPagerInput(/,/^}/p' -e '/^void InputBroker::requestPagerWheelWake(/,/^}/p' \
    -e '/^void InputBroker::processInputEventQueue(/,/^}/p' \
    "$source/input/InputBroker.cpp" > "$scratch/queue-event.inc"
sed -En -e '/powerFSM.add_transition\(&stateLS, isRouter .*EVENT_WAKE_TIMER/p' \
    -e '/powerFSM.add_transition\(&state(LS|DARK|NB), &stateON, EVENT_INPUT/p' \
    "$source/PowerFSM.cpp" > "$scratch/wake-transitions.inc"
for variant in family stock; do
    variant_flags=()
    if [[ "$variant" == family ]]; then
        sed -n '/^int32_t ExternalNotificationModule::runOnce(/,/^}/p' "$source/modules/ExternalNotificationModule.cpp" > "$scratch/wheel-reminder.inc"
        "${CXX:-clang++}" -c "${flags[@]}" -DPAGER_FAMILY_UI=1 -DonLocalInput=recordLocalInput -DonWheelPress=recordWheelPress \
            -I "$tests/include" -I "$source" "$source/graphics/PagerFamilyReminder.cpp" -o "$scratch/reminder.o"
        variant_flags+=(-DPAGER_FAMILY_UI=1 "$scratch/reminder.o")
    fi
    "${CXX:-clang++}" "${flags[@]}" "${variant_flags[@]}" -I "$tests/include" -I "$source" -I "$rotary" -I "$fsm" -I "$scratch" \
        "$source/input/RotaryEncoderImpl.cpp" "$source/mesh/Throttle.cpp" "$rotary/RotaryEncoder.cpp" "$fsm/Fsm.cpp" \
        "$tests/check.cpp" -o "$scratch/wheel-$variant"
    "$scratch/wheel-$variant"
done
