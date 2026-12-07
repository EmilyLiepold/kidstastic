"""Link the Pager display entry points to a synchronous host panel and fault-injectable PSRAM."""
from pathlib import Path
import re
import sys

source = (Path(sys.argv[1]) / "src/graphics/TFTDisplay.cpp").read_text()
for signature in ("TFTDisplay::~TFTDisplay()", "static uint16_t *allocatePagerFrame(", "uint16_t *TFTDisplay::familyDrawBuffer()",
                  "void TFTDisplay::displayFamilyFrame(", "void TFTDisplay::display(bool fromBlank)",
                  "void TFTDisplay::sendCommand(uint8_t com)"):
    match = re.search(r"^" + re.escape(signature) + r"[^\n]*\n\{.*?^\}", source, re.S | re.M)
    if not match:
        # The reference predates the driver-owned drawing buffer.
        if signature.startswith(("static uint16_t", "uint16_t *")) and sys.argv[2] == "reference":
            continue
        raise SystemExit(f"Missing production method {signature}")
    print(match[0])
