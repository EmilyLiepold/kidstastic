#!/usr/bin/env bash
# Compare against the actual previously built source and a host-rendered monochrome frame.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
baseline="${1:?Expected baseline firmware checkout}"
source="${2:?Expected current firmware checkout}/src"
frame="${3:?Expected stock-overlay.ppm from the host suite}"
scratch="$(mktemp -d)"
trap 'rm -rf -- "$scratch"' EXIT
python3 - "$baseline/src/graphics/TFTDisplay.cpp" "$scratch/original.inc" <<'PY'
from pathlib import Path
import sys
s = Path(sys.argv[1]).read_text().split('void TFTDisplay::display(bool fromBlank)', 1)[1]
start = s.index('    if (fromBlank)\n        tft->fillScreen')
Path(sys.argv[2]).write_text(s[start:s.index('\n}\n', start)])
PY
flags=(-std=c++17 -O2 -Wall -Wextra -Werror)
if [[ "$(uname -s)" == Darwin ]]; then
    sdk="$(xcrun --show-sdk-path)"
    flags+=(-isysroot "$sdk" -isystem "$sdk/usr/include/c++/v1")
fi
"${CXX:-clang++}" "${flags[@]}" -I "$source" -I "$scratch" "$here/bench.cpp" -o "$scratch/bench"
"$scratch/bench" "$frame"
