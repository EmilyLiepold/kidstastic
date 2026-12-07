"""Build the pinned NodeDB methods against a synthetic clock and real nanopb records."""

import re
import sys
from pathlib import Path

mesh = Path(sys.argv[1]) / "src/mesh"
source = (mesh / "NodeDB.cpp").read_text()
limit = re.search(r"^#define NUM_ONLINE_SECS .*", source, re.MULTILINE)
if not limit:
    sys.exit("Missing online-node age limit")
print(limit[0])
for signature in (
    "static uint32_t secondsSince(",  # Introduced by the optimization; absent in the reference firmware.
    "uint32_t sinceLastSeen(",
    "uint32_t sinceReceived(",
    "size_t NodeDB::getNumOnlineMeshNodes(",
    "void NodeDB::sortMeshDB(",
    "bool Throttle::isWithinTimespanMs(",
):
    if signature.startswith("bool Throttle"):
        source = (mesh / "Throttle.cpp").read_text()
    match = re.search(rf"^{re.escape(signature)}[^\n]*\n\{{\n.*?^\}}", source, re.MULTILINE | re.DOTALL)
    if not match:
        if signature.startswith("static uint32_t"):
            continue
        sys.exit(f"Missing pinned method {signature}")
    print(match[0])
