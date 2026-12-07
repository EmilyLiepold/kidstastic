#!/usr/bin/env bash
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
firmware="$(cd "${1:?Expected firmware checkout}" && pwd)"
scratch="$(mktemp -d)"
trap 'rm -rf -- "$scratch"' EXIT
for inc in configuration FSCommon NodeDB SPILock SafeFile; do touch "$scratch/$inc.h"; done
mkdir -p "$scratch/graphics/draw" "$scratch/gps"
touch "$scratch/graphics/draw/MessageRenderer.h" "$scratch/gps/RTC.h"
# Compile the entire translation unit, interposing only the pool allocation
# and replacing the board's clock, filesystem and singleton dependencies.
sed 's/malloc(MESSAGE_TEXT_POOL_SIZE)/poolAlloc(MESSAGE_TEXT_POOL_SIZE)/' "$firmware/src/MessageStore.cpp" > "$scratch/MessageStore.cpp"
flags=(-std=c++17 -Wall -Wextra -Werror -O2 -DHAS_SCREEN=1 -DT_LORA_PAGER -DPAGER_FAMILY_UI
    -I "$scratch" -I "$firmware/src" -I "$firmware/src/mesh/generated" -I "$firmware/.pio/libdeps/tlora-pager-family/Nanopb" -include "$here/fixture.h")
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi
build() {
    "${CXX:-clang++}" "${flags[@]}" "$@" "$scratch/MessageStore.cpp" "$here/check.cpp" -o "$scratch/check"
}
if [[ "${2:-}" == --reference ]]; then flags+=(-DMESSAGE_STORE_REFERENCE); fi
build -DENABLE_MESSAGE_PERSISTENCE=1
"$scratch/check" "${@:2}"
if [[ "${2:-}" == --reference ]]; then exit 0; fi
PAGER_TEST_NO_POOL=1 "$scratch/check"
build -DENABLE_MESSAGE_PERSISTENCE=0
"$scratch/check"
PAGER_TEST_NO_POOL=1 "$scratch/check"
build -DENABLE_MESSAGE_PERSISTENCE=0 -DMESSAGE_TEXT_POOL_SIZE=427
"$scratch/check"
build -DENABLE_MESSAGE_PERSISTENCE=1 -DMESSAGE_TEXT_POOL_SIZE=8
"$scratch/check"
printf '%s\n' 'Message history passed full and sparse retention, fixed records, autosave/reload, bounded UTF-8, exact byte spans, allocation failure and small pools.'
