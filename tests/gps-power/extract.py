from pathlib import Path
import re
import sys

gps = Path(sys.argv[1]) / "gps"
source = (gps / "GPS.cpp").read_text()
commands = (gps / "ubx.h").read_text()
for text, prefix in (
    (source, "int32_t GPS::runFamilyGpsPowerPolicy("),
    (commands, "static uint8_t _message_PMREQ_10[] PROGMEM = "),
):
    match = re.search(rf"^{re.escape(prefix)}.*?^\}};?", text, re.MULTILINE | re.DOTALL)
    if not match:
        sys.exit(f"Missing production definition: {prefix}")
    print(match[0])
