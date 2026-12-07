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
threads="$source/../.pio/libdeps/tlora-pager-family/ArduinoThread"
flags+=(-DARDUINO=10800 -I "$threads")
sources+=("$threads/Thread.cpp" "$threads/ThreadController.cpp")
sed -n -e '/^void InputBroker::registerSource(/,/^}/p' -e '/^bool InputBroker::wakeForPagerInput(/,/^}/p' \
    -e '/^int InputBroker::handleInputEvent(/,/^}/p' \
    "$source/input/InputBroker.cpp" > "$scratch/broker.inc"
sed -n '/^esp_sleep_wakeup_cause_t doLightSleep(/,/^}/p' "$source/sleep.cpp" > "$scratch/light-sleep.inc"
sed -n -e '/^int32_t ExternalNotificationModule::runOnce(/,/^}/p' \
    -e '/^void ExternalNotificationModule::stopNow(/,/^}/p' \
    -e '/^void ExternalNotificationModule::familyReminderSettingsChanged(/,/^}/p' \
    "$source/modules/ExternalNotificationModule.cpp" > "$scratch/reminder-order.inc"
test -s "$scratch/light-sleep.inc"
for variant in family stock; do
    variant_flags=()
    if [[ "$variant" == family ]]; then
        variant_flags+=(-DPAGER_FAMILY_UI=1 "$source/graphics/PagerFamilyReminder.cpp")
    fi
    "${CXX:-clang++}" "${flags[@]}" "${variant_flags[@]}" -DHAS_SCREEN=1 -I "$tests/include" -I "$source" -I "$scratch" \
        "${sources[@]}" "$tests/check.cpp" -o "$scratch/check-$variant"
    "$scratch/check-$variant"
done
