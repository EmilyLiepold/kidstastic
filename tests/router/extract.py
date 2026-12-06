"""Extract full routing methods for the host harness's mock radio and queue."""

from pathlib import Path
import re
import sys

mesh = Path(sys.argv[1]) / "src" / "mesh"
methods = (
    ("ReliableRouter.cpp", "ErrorCode ReliableRouter::send("),
    ("ReliableRouter.cpp", "bool ReliableRouter::shouldFilterReceived("),
    ("NextHopRouter.cpp", "int32_t NextHopRouter::doRetransmissions("),
)
for filename, signature in methods:
    source = (mesh / filename).read_text()
    match = re.search(rf"^{re.escape(signature)}[^\n]*\n\{{\n.*?^\}}\s*$", source, re.MULTILINE | re.DOTALL)
    if not match:
        sys.exit(f"Cannot identify {signature} in {filename}. Check the port against this upstream version.")
    print(match[0].strip())

canned_header = (mesh.parent / "modules" / "CannedMessageModule.h").read_text()
pattern = r"^    virtual bool wantPacket\([^\n]*\n    \{\n.*?^    \}"
match = re.search(pattern, canned_header, re.MULTILINE | re.DOTALL)
if not match:
    sys.exit("Cannot identify CannedMessageModule::wantPacket in the upstream header.")
print("struct CannedInterest : PacketInterest {")
print(match[0])
print("};")

canned_source = (mesh.parent / "modules" / "CannedMessageModule.cpp").read_text()
signature = "ProcessMessage CannedMessageModule::handleReceived("
match = re.search(rf"^{re.escape(signature)}[^\n]*\n\{{\n.*?^\}}\s*$", canned_source, re.MULTILINE | re.DOTALL)
if not match:
    sys.exit("Cannot identify CannedMessageModule::handleReceived in the upstream source.")
print(match[0].strip())
