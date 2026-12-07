"""Extract the Pager notification scheduler for fake-clock replay."""

from pathlib import Path
import sys


source = Path(sys.argv[1]).read_text()


def definition(name):
    start = source.index(f"ExternalNotificationModule::{name}(")
    start = source.rfind("\n", 0, start) + 1
    end = source.index("\n}", start)
    return source[start:end + 2]


for method in (
    "familyReminderContext",
    "notifyFamilyMessage",
    "familyMessagePainted",
    "familyReminderSettingsChanged",
    "setMute",
    "runOnce",
    "wantPacket",
):
    print(definition(method))
