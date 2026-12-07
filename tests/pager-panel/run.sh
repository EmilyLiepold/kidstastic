#!/usr/bin/env bash
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
firmware="$(cd "${1:?Expected firmware checkout}" && pwd)"
shift
scratch="$(mktemp -d)"
trap 'rm -rf -- "$scratch"' EXIT
flags=(-std=c++17 -O2 -Wall -Wextra -Werror -DT_LORA_PAGER -DPAGER_FAMILY_UI)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi
mode=candidate
if [[ "${1:-}" == --reference ]]; then
    flags+=(-DPAGER_PANEL_REFERENCE)
    mode=reference
    shift
fi
python3 "$here/extract.py" "$firmware" "$mode" > "$scratch/driver.inc"
"${CXX:-clang++}" "${flags[@]}" -I "$here/include" -I "$firmware/src" -I "$scratch" "$here/check.cpp" -o "$scratch/check"
"$scratch/check" "$@"
