"""Keep the pinned Pager's board-level GNSS startup fix in the overlay."""

import re
import sys
from pathlib import Path

variant = Path(sys.argv[1]) / "variants/esp32s3/tlora-pager/variant.cpp"
text = variant.read_text()
body = text.split("void earlyInitVariant()", 1)[1]
body = re.sub(r"//[^\n]*", "", body)
steps = re.findall(r"(?:io\.(?:pinMode|digitalWrite)|delay)\([^\n;]+\);", body)
start = steps.index("io.digitalWrite(EXPANDS_GPS_EN, HIGH);")
assert steps[start:start + 6] == [
    "io.digitalWrite(EXPANDS_GPS_EN, HIGH);",
    "io.pinMode(EXPANDS_GPS_RST, OUTPUT);",
    "io.digitalWrite(EXPANDS_GPS_RST, LOW);",
    "delay(10);",
    "io.digitalWrite(EXPANDS_GPS_RST, HIGH);",
    "delay(150);",
]
assert steps.count("io.digitalWrite(EXPANDS_GPS_RST, LOW);") == 1
print("Pager GNSS startup: power, active-low reset, and boot delay checked")
