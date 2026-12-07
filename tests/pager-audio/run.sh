#!/usr/bin/env bash
set -euo pipefail

tests="$(cd "$(dirname "$0")" && pwd)"
firmware="$(cd "${1:?firmware checkout required}" && pwd)"
audio="$firmware/.pio/libdeps/tlora-pager-family/ESP8266Audio/src"
sam="$firmware/.pio/libdeps/tlora-pager-family/ESP8266SAM/src"
scratch="$(mktemp -d "${TMPDIR:-/tmp}/pager-audio.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT
cd "$scratch"

# Use the device's audio owner and pinned decoder/output. Substitute only the
# board services, speech stimulus and ESP-IDF sink below them.
cp "$firmware/src/AudioThread.h" .
sed -n '/^struct ToneDuration {/,/^void playTones(/p' "$firmware/src/buzz/buzz.cpp" | sed '$d' > system-tones.inc
python3 "$tests/../reminder/extract.py" "$firmware/src/modules/ExternalNotificationModule.cpp" > reminder-methods.inc
mkdir concurrency
for header in PowerFSM.h concurrency/OSThread.h configuration.h main.h sleep.h ExtensionIOXL9555.hpp; do
    echo '#include "board.h"' > "$header"
done
cxx="${CXX:-clang++}"
flags=(-std=c++17 -O2 -DHAS_I2S -DESP32 -DT_LORA_PAGER -DUSE_XL9555 -DPAGER_FAMILY_UI -I . -I "$tests/include" -I "$audio" -I "$sam" -I "$firmware/src")
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi
tone="$(sed -n 's/.*familyRingtone\[\] = "\([^"]*\)";/\1/p' "$firmware/src/modules/ExternalNotificationModule.cpp")"
test -n "$tone"
# The unmodified reference packs negative signed samples with a left shift.
# Disable that UBSan check on the pinned library source alone.
"$cxx" "${flags[@]}" -fno-sanitize=shift-base -c "$audio/AudioOutputI2S.cpp" -o stock.o
"$cxx" "${flags[@]}" -fno-sanitize=shift-base -c "$sam/ESP8266SAM.cpp" -o speech.o
"$cxx" "${flags[@]}" "-DFAMILY_TONE=\"$tone\"" "$audio/AudioGeneratorRTTTL.cpp" "$audio/AudioFileSourcePROGMEM.cpp" stock.o speech.o \
    "$firmware/src/graphics/PagerFamilyReminder.cpp" "$tests/check.cpp" -o check
./check
