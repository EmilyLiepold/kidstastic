#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    printf 'Usage: %s PATH_TO_BUILT_FIRMWARE_CHECKOUT\n' "$0" >&2
    exit 2
fi

test_dir="$(cd "$(dirname "$0")" && pwd)"
firmware="$(cd "$1" && pwd)"
tinygps="$firmware/.pio/libdeps/tlora-pager-family/TinyGPSPlus/src"
if [[ ! -f "$tinygps/TinyGPS++.cpp" ]]; then
    printf 'Build the tlora-pager-family target before running the GNSS isolation checks.\n' >&2
    exit 2
fi

scratch="$(mktemp -d "${TMPDIR:-/tmp}/family-pager-position.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT
flags=(-std=c++17 -O2 -Wall -Wextra -DPAGER_FAMILY_UI=1 -DARDUINO=10800)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi

python3 "$test_dir/extract.py" "$firmware" > "$scratch/production.inc"
includes=(-I "$test_dir/include" -I "$firmware/src" -I "$tinygps" -I "$scratch")
"${CXX:-clang++}" "${flags[@]}" -Wno-deprecated-declarations "${includes[@]}" \
    -c "$tinygps/TinyGPS++.cpp" -o "$scratch/tinygps.o"
"${CXX:-clang++}" "${flags[@]}" -Werror "${includes[@]}" "$scratch/tinygps.o" "$test_dir/check.cpp" -o "$scratch/check"
"$scratch/check"
