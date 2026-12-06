"""Compile RadioLib's result and queue entry points against a synthetic radio."""

from pathlib import Path
import re
import sys

source = (Path(sys.argv[1]) / "src/mesh/RadioLibInterface.cpp").read_text()
signatures = (
    "static void reportLocalTxResult(",
    "ErrorCode RadioLibInterface::send(",
    "bool RadioLibInterface::cancelSending(",
    "void RadioLibInterface::handleTransmitInterrupt(",
    "void RadioLibInterface::completeSending(",
    "bool RadioLibInterface::startSend(",
)
for signature in signatures:
    match = re.search(rf"^{re.escape(signature)}[^\n]*\n\{{\n.*?^\}}", source, re.MULTILINE | re.DOTALL)
    if not match:
        sys.exit(f"Cannot identify {signature} in RadioLibInterface.cpp.")
    print(match[0])
