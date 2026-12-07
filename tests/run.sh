#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    printf 'Usage: %s PATH_TO_BUILT_FIRMWARE_CHECKOUT\n' "$0" >&2
    exit 2
fi

tests="$(cd "$(dirname "$0")" && pwd)"
firmware="$(cd "$1" && pwd)"
dependencies="$firmware/.pio/libdeps/tlora-pager-family"
source="$firmware/src"
fonts="$dependencies/ESP8266 and ESP32 OLED driver for SSD1306 displays/src"
audio="$dependencies/ESP8266Audio/src"
cxx="${CXX:-clang++}"
preview_dir="${PAGER_PREVIEW_DIR:-}"
if [[ -n "$preview_dir" && "$preview_dir" != /* ]]; then
    preview_dir="$PWD/$preview_dir"
fi

if [[ ! -f "$fonts/OLEDDisplayFonts.cpp" || ! -f "$audio/AudioGeneratorRTTTL.cpp" || ! -f "$dependencies/Nanopb/pb.h" ]]; then
    printf 'Build the tlora-pager-family target before running the host checks.\n' >&2
    exit 2
fi

scratch="$(mktemp -d "${TMPDIR:-/tmp}/family-pager-test.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT
cd "$scratch"

flags=(-std=c++17 -O2 -Wall -Wextra -Werror -DPAGER_FAMILY_UI=1)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi

chat_flags=(-DHAS_SCREEN=1 -DST7796_CS=0 -DPROGMEM= -include cstdint -I "$tests/chat/include" -I "$source" -I "$fonts")
"$cxx" "${flags[@]}" "${chat_flags[@]}" -DdrawFrame=drawFirmwarePixels \
    -c "$source/graphics/PagerFamilyChatView.cpp" -o renderer.o
"$cxx" "${flags[@]}" "${chat_flags[@]}" renderer.o \
    "$source/graphics/PagerFamilyUI.cpp" "$source/graphics/PagerFamilyChannel.cpp" "$source/graphics/PagerFamilyEmoji.cpp" \
    "$source/graphics/EmoteRenderer.cpp" "$source/graphics/emotes.cpp" \
    "$fonts/OLEDDisplayFonts.cpp" "$tests/chat/check.cpp" -o chat
./chat
if [[ -n "$preview_dir" ]]; then
    mkdir -p -- "$preview_dir"
    cp -- ./*.ppm "$preview_dir/"
fi

bash "$tests/emoji-catalog/run.sh" "$firmware"
bash "$tests/emoji-keyboard/run.sh" "$firmware"
bash "$tests/pager-refresh/run.sh" "$firmware"
bash "$tests/pager-mono/run.sh" "$firmware"
bash "$tests/pager-panel/run.sh" "$firmware"
bash "$tests/pager-panel/st7796.sh" "$firmware"
bash "$tests/pager-audio/run.sh" "$firmware"
bash "$tests/node-db/run.sh" "$firmware"
bash "$tests/message-store/run.sh" "$firmware"
bash "$tests/reminder-input/run.sh" "$firmware"

proto_flags=(-I "$source" -I "$source/mesh/generated" -I "$dependencies/Nanopb")
"$cxx" "${flags[@]}" -I "$tests/channel/include" "${proto_flags[@]}" \
    "$source/graphics/PagerFamilyChannel.cpp" "$tests/channel/check.cpp" -o channel
./channel

"$cxx" "${flags[@]}" -I "$tests/family-history-store/include" "${proto_flags[@]}" \
    "$source/graphics/PagerFamilyHistoryStore.cpp" "$tests/family-history-store/check.cpp" -o history-store
./history-store

"$cxx" "${flags[@]}" -I "$source" \
    "$source/graphics/PagerFamilyLocationData.cpp" "$tests/location-data/check.cpp" -o location-data
./location-data

"$cxx" "${flags[@]}" -I "$source" "$source/graphics/PagerFamilyLocationData.cpp" "$tests/brightness/check.cpp" -o brightness
./brightness
bash "$tests/pager-backlight/run.sh" "$firmware"

"$cxx" "${flags[@]}" -I "$tests/home/include" -I "$tests/alerts/include" -I "$source" \
    "$source/graphics/PagerFamilyHome.cpp" "$source/graphics/PagerFamilyLocationData.cpp" "$tests/home/check.cpp" -o home
./home
bash "$tests/home-store/run.sh" "$firmware"

stock_codec=("$source/graphics/PagerFamilyStockPosition.cpp" "$tests/stock-location/position-descriptor.cpp")
nanopb_code=("$dependencies/Nanopb"/pb_{common,decode,encode}.c)
"$cxx" "${flags[@]}" "${proto_flags[@]}" "$source/graphics/PagerFamilyLocationData.cpp" \
    "${stock_codec[@]}" "$tests/stock-location/check.cpp" -x c++ "${nanopb_code[@]}" -o stock-location
./stock-location

"$cxx" "${flags[@]}" -I "$tests/location/include" "${proto_flags[@]}" \
    "$source/graphics/PagerFamilyChannel.cpp" "$source/graphics/PagerFamilyLocationData.cpp" \
    "${stock_codec[@]}" "$source/graphics/PagerFamilyLocation.cpp" "$tests/location/check.cpp" \
    -x c++ "${nanopb_code[@]}" -o location
./location

bash "$tests/position-isolation/run.sh" "$firmware"
python3 "$tests/pager-gps-reset/check.py" "$firmware"
"$cxx" "${flags[@]}" -I "$tests/alerts/include" "${proto_flags[@]}" \
    "$source/graphics/PagerFamilyAlerts.cpp" "$tests/alerts/check.cpp" -o alerts
./alerts

python3 "$tests/reminder/extract.py" "$source/modules/ExternalNotificationModule.cpp" > reminder-methods.inc
python3 "$tests/reminder/extract-sleep.py" "$source" > reminder-sleep.inc
"$cxx" "${flags[@]}" -I "$scratch" -I "$tests/alerts/include" -I "$source" \
    "$source/graphics/PagerFamilyReminder.cpp" "$tests/reminder/check.cpp" -o reminder
./reminder

python3 "$tests/router/extract.py" "$firmware" > selected-methods.inc
"$cxx" "${flags[@]}" -I "$scratch" "$tests/router/check.cpp" -o router
./router

python3 "$tests/radio-result/extract.py" "$firmware" > radio-methods.inc
"$cxx" "${flags[@]}" -I "$scratch" "$tests/radio-result/check.cpp" -o radio-result
./radio-result

notification_source="$source/modules/ExternalNotificationModule.cpp"
tone="$(sed -n 's/.*familyRingtone\[\] = "\([^"]*\)";/\1/p' "$notification_source")"
test -n "$tone"
sed -n '/^void ExternalNotificationModule::playFamilyAlert(.*)$/,/^}$/p' "$notification_source" > family-alert-output.inc
test -s family-alert-output.inc
"$cxx" "${flags[@]}" -I "$scratch" -I "$tests/alerts/include" -I "$audio" "-DFAMILY_TONE=\"$tone\"" \
    "$audio/AudioGeneratorRTTTL.cpp" "$tests/alerts/check-tone.cpp" -o tone
./tone
