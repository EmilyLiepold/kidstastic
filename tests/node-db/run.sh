#!/usr/bin/env bash
set -euo pipefail

tests="$(cd "$(dirname "$0")" && pwd)"
firmware="$(cd "${1:?Expected a built firmware checkout}" && pwd)"
deps="$firmware/.pio/libdeps/tlora-pager-family/Nanopb"
scratch="$(mktemp -d "${TMPDIR:-/tmp}/pager-node-db.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT

flags=(-std=c++17 -O2 -Wall -Wextra -Werror)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi

python3 "$tests/extract.py" "$firmware" > "$scratch/node-db.inc"
"${CXX:-clang++}" "${flags[@]}" -I "$scratch" -I "$firmware/src/mesh" -I "$firmware/src/mesh/generated" \
    -I "$deps" "$tests/check.cpp" -o "$scratch/check"
"$scratch/check" "${2:-}"
