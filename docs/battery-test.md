# Two-day battery check

The goal is 48 hours unplugged with about 20% left, including a night on standby. For the Pager's nominal 1,500 mAh pack that means roughly 25 mA average. This is a design budget, not a measured runtime.

## Start with the settings that do not change radio sleep

- Leave the handheld in Client mode. Keep the same channel, modem preset, and radio power.
- Start with **45 seconds** for Screen On Duration. Keep the display comfortably readable outdoors, and turn off Wi-Fi on the handheld if unused. Change one setting at a time for comparisons.
- Keep GPS and Family privacy settings intact. A Home waypoint stays on the device. Keep public-channel position precision off if you do not want to share location on it.
- Test Power Saving separately at home before relying on it. It uses light sleep, which keeps the radio listening in the intended configuration, but this firmware's upstream baseline predates [LoRa IRQ sleep-entry fixes](https://github.com/meshtastic/firmware/pull/11967). Do not use deep sleep as a substitute for an always-reachable pager.

## Reproduce your family's usage

1. Charge fully and unplug USB. Note the firmware, settings, starting battery, and test location. Run an ordinary day, overnight standby, and a second ordinary day. Try two sent and two received messages per waking hour as a starting workload. Read most messages normally and leave one unread through the two- and four-minute alerts, then open Family chat and check that the six-minute alert does not occur.
2. Send test messages with the screen off as well as while reading chat, especially shortly before and after the light-sleep entry time if experimenting with Power Saving. Check direct and porch-assisted reception at a representative location. Record missed or unusually delayed messages instead of relying on a relay indicator. Include a quick Home/Find Family check outdoors.
3. Record battery at roughly 12, 24, 36 and 48 hours. Compare the same Pager, location and workload with one setting changed. The displayed percentage is approximate. A battery-side logger or a validated fuel-gauge capacity delta can distinguish smaller changes; a USB meter while charging changes the power state and is not an unplugged measurement.

Pass if the Pager makes it through 48 hours with roughly 20% remaining, and screen-off messaging and alerts remain reliable. Record the result before changing firmware power defaults.

See [LilyGO hardware specifications](https://wiki.lilygo.cc/products/t-lora-series/t-lora-pager/), [Meshtastic display settings](https://meshtastic.org/docs/configuration/radio/display/), and [Meshtastic power settings](https://meshtastic.org/docs/configuration/radio/power/).
