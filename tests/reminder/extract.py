"""Extract the Pager notification scheduler for fake-clock replay."""

from pathlib import Path
import sys


source = Path(sys.argv[1]).read_text()


def definition(name):
    start = source.index(f"ExternalNotificationModule::{name}(")
    start = source.rfind("\n", 0, start) + 1
    end = source.index("\n}", start)
    return source[start:end + 2]


# Extract the Pager value independently of the host compiler's board defines.
if "static constexpr int32_t i2sPlaybackPollMs" in source:
    print(next(line for line in source.splitlines() if line.startswith("static constexpr int32_t i2sPlaybackPollMs")))

for method in (
    "familyReminderContext",
    "familyAlertSleepBudgetMs",
    "notifyFamilyMessage",
    "familyConversationRead",
    "familyReminderSettingsChanged",
    "playFamilyAlert",
    "setMute",
    "runOnce",
    "wantPacket",
):
    print(definition(method))
