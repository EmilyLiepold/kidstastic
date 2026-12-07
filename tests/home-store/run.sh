#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    printf 'Usage: %s PATH_TO_FIRMWARE_CHECKOUT\n' "$0" >&2
    exit 2
fi

tests="$(cd "$(dirname "$0")" && pwd)"
source="$(cd "$1" && pwd)/src"
scratch="$(mktemp -d "${TMPDIR:-/tmp}/family-pager-home-store.XXXXXX")"
trap 'rm -rf -- "$scratch"' EXIT

flags=(-std=c++17 -O2 -Wall -Wextra -Werror -DPAGER_FAMILY_UI=1 -DARCH_ESP32=1 -DHAS_SCREEN=0)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi

python3 - "$source/mesh/NodeDB.cpp" > "$scratch/factory-reset.inc" <<'PY'
from pathlib import Path
import sys

source = Path(sys.argv[1]).read_text(encoding='utf-8')
start = source.index('bool NodeDB::factoryReset(')
end = source.index('\nvoid NodeDB::', start)
print(source[start:end])
PY

"${CXX:-clang++}" "${flags[@]}" -I "$tests/include" -I "$scratch" -I "$source" \
    "$source/graphics/PagerFamilyHomeStore.cpp" "$tests/check.cpp" -o "$scratch/check"
for scenario in store corrupt-short corrupt-long corrupt-format corrupt-coordinate \
    partial partial-empty partial-failure full full-fallback full-failure; do
    "$scratch/check" "$scenario"
done
