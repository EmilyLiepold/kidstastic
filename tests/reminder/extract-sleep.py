"""Exercise the actual ESP32 light-sleep state and timer-arm code with a fake RTC."""

from pathlib import Path
import sys

src = Path(sys.argv[1])
driver = (src / "sleep.cpp").read_text()
start = driver.index("esp_sleep_wakeup_cause_t doLightSleep(")
end = driver.index("\n}", start) + 2
print(driver[start:end])

fsm = (src / "PowerFSM.cpp").read_text()
start = fsm.index("static uint32_t secsSlept;")
end = fsm.index("static void lsExit()", start)
print(fsm[start:end])
