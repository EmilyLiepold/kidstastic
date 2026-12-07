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

router = (mesh / "Router.cpp").read_text()
receive = re.search(r"^void Router::handleReceived\([^\n]*\n\{\n.*?^\}\s*$", router, re.MULTILINE | re.DOTALL)
if not receive:
    sys.exit("Cannot identify Router::handleReceived in the upstream source.")
gate = re.search(
    r"^#ifdef PAGER_FAMILY_UI\n(    if \(graphics::PagerFamilyLocation::isFamilyRecord\(\*p\)\) \{\n"
    r".*?^    \})\n#endif\n\s*// call modules here",
    receive[0],
    re.MULTILINE | re.DOTALL,
)
if not gate:
    sys.exit("Cannot identify the private family location gate before Router's module dispatch.")
print("void ReceiveGate::handle(meshtastic_MeshPacket *p, RxSource src, meshtastic_MeshPacket *p_encrypted, bool skipHandle)")
print("{")
print(gate[1])
print("    ++genericCalls;")
print("    packetPool.release(p_encrypted);")
print("}")

send = re.search(r"^ErrorCode Router::send\([^\n]*\n\{\n.*?^\}\s*$", router, re.MULTILINE | re.DOTALL)
if not send:
    sys.exit("Cannot identify Router::send in the upstream source.")
guarded_mqtt = (r"if\s*\(\s*p_decoded\s*&&\s*moduleConfig\.mqtt\.enabled\s*&&\s*isFromUs\(p\)\s*&&\s*mqtt\s*\)"
                r"\s*\{\s*mqtt->onSend\(\*p,\s*\*p_decoded,\s*chIndex\);")
if (not re.search(r"\bprivateLocation\s*=\s*privatePositionRoute\(\*p\);", send[0])
        or "if (privateLocation && !graphics::PagerFamilyLocation::isPendingPosition(*p))" not in send[0]
        or "if (isFromUs(p) && !privateLocation)" not in send[0]
        or not re.search(r"\bp_decoded\s*=\s*privateLocation\s*\?\s*nullptr\s*:\s*packetPool\.allocCopy\(\*p\);", send[0])
        or not re.search(guarded_mqtt, send[0])
        or send[0].count("mqtt->onSend(") != 1):
    sys.exit("Router::send no longer omits the private location plaintext copy or guards MQTT publication.")
