#!/usr/bin/env bash
set -euo pipefail
tests="$(cd "$(dirname "$0")" && pwd)"
firmware="$(cd "$1" && pwd)"
scratch="$(mktemp -d "${TMPDIR:-/tmp}/pager-backlight.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT
flags=(-std=c++17 -O2 -Wall -Wextra -Werror)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all)
fi
"${CXX:-clang++}" "${flags[@]}" -I "$firmware/src" "$tests/check.cpp" -o "$scratch/check"
"$scratch/check"
