"""Compile the production capture and receive-only position methods with the actual host NMEA parser."""

from pathlib import Path
import re
import sys

source = Path(sys.argv[1]) / "src"
for filename, signature in (
    ("gps/GPS.cpp", "FamilyGpsSnapshot getFamilyGpsSnapshot("),
    ("gps/GPS.cpp", "FamilyGpsSnapshot getFamilyGpsShareSnapshot("),
    ("gps/GPS.cpp", "void setFamilyGpsTracking("),
    ("gps/GPS.cpp", "long GPS::tillRun("),
    ("gps/GPS.cpp", "static int32_t toDegInt("),
    ("gps/GPS.cpp", "void GPS::captureFamilyGpsSentence("),
    ("gps/RTC.cpp", "time_t gm_mktime("),
):
    text = (source / filename).read_text()
    match = re.search(rf"^{re.escape(signature)}[^\n]*\n\{{\n.*?^\}}\s*$", text, re.MULTILINE | re.DOTALL)
    if not match:
        sys.exit(f"Cannot identify {signature} in {filename}. Check the port against this upstream version.")
    print(match[0].strip())

position = (source / "modules/PositionModule.cpp").read_text()
methods = re.search(r"^#ifdef PAGER_FAMILY_UI\n(meshtastic_MeshPacket \*PositionModule::allocReply\(\).*?)^#else\n",
                    position, re.MULTILINE | re.DOTALL)
if not methods:
    sys.exit("Cannot identify the production Family receive-only position module.")
print(methods[1].strip())
