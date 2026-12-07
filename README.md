# T-LoRa Pager system fork

This local performance fork starts at Kidstastic `5548371` and Meshtastic `v2.7.26.54e0d8d`. It builds two ESP32-S3 targets. Choose `tlora-pager-family` for the Kidstastic interface and its private Family location controls. Choose `tlora-pager` for the standard Meshtastic interface and its stock channel and position settings. Both use the updated display, keyboard, rotary, ringtone, and node database paths.

The browser updater below installs the public Kidstastic release. To reproduce the fork's Family package, follow **Build and validate**. To build the standard interface, activate the same virtual environment and run these commands from this repository:

```sh
git clone --branch v2.7.26.54e0d8d --depth 1 --recurse-submodules --shallow-submodules https://github.com/meshtastic/firmware.git upstream
git -C upstream apply --index ../patches/tlora-pager-family.patch
python -m platformio run -d upstream -e tlora-pager -t mtjson
python scripts/package.py verify-images tlora-pager upstream/.pio/build/tlora-pager
```

The sanitizer suite exercises both keyboard modes, the stock display, ringing tones and node ordering. For a before/after display comparison, save the native frames with `PAGER_PREVIEW_DIR` when running the suite, then pass the two firmware checkouts and `stock-overlay.ppm` to `bash tests/pager-mono/bench.sh`. To time the node database on the same host, run `bash tests/node-db/run.sh BASELINE --bench-reference` and `bash tests/node-db/run.sh CANDIDATE --bench`.

The local nightly candidate also exercises the keyboard’s cold-start interrupt and held-wheel wake, message-history slot ownership, display DMA, sound backpressure and the two-minute Family reminder during ESP32 light sleep. The host harness runs production code with simulated keypad, RTC, display bus and audio descriptors. Use a physical Pager to measure latency, audible clicks and battery current.

To replay every pixel from the Family UI workload through the panel presenter, capture a trace in a directory with 600 MB free. The two checkouts below use the same pinned Meshtastic source. Apply the fork’s `12e3eb7` overlay to the reference and the current patch to the candidate.

```sh
PAGER_PANEL_TRACE="$PWD/panel.raw" SANITIZE=1 bash tests/run.sh /path/to/candidate
bash tests/pager-panel/run.sh /path/to/reference --reference --trace < panel.raw
bash tests/pager-panel/run.sh /path/to/candidate --trace < panel.raw
bash tests/pager-panel/st7796.sh /path/to/candidate --trace < panel.raw
```

## Kidstastic setup

For a realistic two-day runtime check, see the [battery test guide](docs/battery-test.md).

On the Pager, open **Reply → Settings → Brightness** for **Low**, **Normal**, or **Outdoor**. The Pager saves your choice and restores it after screen wake. Below 40% battery it uses Low. Outdoor drops to Normal near a saved Home, or after three hours without a GPS fix that shows movement of at least 50 m. Moving away or selecting Outdoor again can restore Outdoor, subject to the battery and Home rules. Brightness does not start GPS searches.

A two-way neighborhood pager for families. This independent Meshtastic firmware overlay gives the **LilyGO T-LoRa Pager** one simple chat called **Family**. An adult can use a regular Meshtastic app paired to a second radio. They don't need another Pager.

**Start here:** [Open the browser updater](https://espressif.github.io/esp-launchpad/?flashConfigURL=https%3A%2F%2Fgithub.com%2FEmilyLiepold%2Fkidstastic%2Freleases%2Flatest%2Fdownload%2Flaunchpad.toml&crossDomain=true) · [What you'll need](#what-youll-need) · [Set up the Family chat](#set-up-the-family-chat)

> Buildings, terrain, and interference can stop a radio message getting through. A mesh relay means another radio forwarded the message. Somebody still needs to read it and reply. Agree on a fallback meeting place or a trusted adult your child can ask for help. For urgent help, call emergency services.

## What you'll need

- **Child** needs a [LilyGO T-LoRa Pager](https://meshtastic.org/docs/hardware/devices/lilygo/tpager/) for your region. This build is only for that model.
- **Adult** needs a second compatible Meshtastic LoRa radio for the same band and the [Meshtastic app](https://meshtastic.org/docs/software/) on a phone paired to that radio. The second radio sends and receives LoRa messages for the phone.
- **Setup** requires a computer with Chrome, Edge, or compatible Chromium, a USB **data** cable, and internet access to download firmware. Once set up, nearby radios can exchange messages without internet.

## Install or update

**Already running Meshtastic on the Pager?** If it uses the stock partition layout, use the updater below. It replaces the app and keeps your channel settings. Keep a private copy of the Family channel configuration first. The QR code or link contains the secret key.

**Brand new, running other firmware, or unsure?** First use the [official Meshtastic flasher](https://flasher.meshtastic.org/) to select **LILYGO T-LoRa Pager** and install official firmware from scratch. A full install can erase existing settings. Let it boot into Meshtastic before using the updater below.

1. On your computer, plug in the **LilyGO T-LoRa Pager**. Close other browser tabs or apps using its USB serial connection.
2. [Open the Kidstastic updater](https://espressif.github.io/esp-launchpad/?flashConfigURL=https%3A%2F%2Fgithub.com%2FEmilyLiepold%2Fkidstastic%2Freleases%2Flatest%2Fdownload%2Flaunchpad.toml&crossDomain=true).
3. In **Quick Start**, choose **Connect** and select the Pager's USB serial port. In **Select Application**, choose **Kidstastic** (labeled **Family Pager** in older releases). Choose **Flash** and keep the cable connected until it finishes. Restart the Pager if it doesn't restart on its own.

**No serial port?** Try a known data cable and another USB port. If needed, hold **BOOT**, tap **RST**, then release **BOOT**. Reconnect in the flasher and restart the device after flashing. [LilyGO bootloader guide](https://github.com/Xinyuan-LILYGO/LilyGoLib/blob/master/docs/lilygo-t-lora-pager.md#entering-download-mode-on-the-t-lora-pager)

The updater follows the [latest published release](https://github.com/EmilyLiepold/kidstastic/releases/latest).

## Set up the Family chat

1. **Pair each radio with the Meshtastic app.** Configure the right **LoRa region** for where you live, and use matching modem preset and frequency slot on both radios. Match these settings separately from the chat channel.
2. **Make one private channel named `Family`.** On one radio, add a channel named exactly `Family` with a randomly generated 16- or 32-byte channel key. Import the same channel QR or link on the other radio. Keep the key private and turn Family MQTT uplink off. Turn position sharing off on public channels on both radios unless you've deliberately configured and tested it. [Channel setup guide](https://meshtastic.org/docs/software/android/user/messages-and-channels/) · [Radio settings](https://meshtastic.org/docs/configuration/radio/lora/)
3. **Give both radios recognizable names.** You could use `Mom` and `Pager`. If you want short canned replies, configure the Pager's [Canned Message module](https://meshtastic.org/docs/configuration/module/canned-message/) in the app.
4. **Test both ways, then outside.** Send “Can you see this?” from the adult's Family chat and have your child reply on the Pager. Test with the adult phone locked, check the Pager's sound or vibration, then repeat in the places you actually go. Decide together what to do if no reply comes.

**Nothing arrives?** Start with both radios nearby. Check that both are using the same band, LoRa region, modem preset, and frequency slot. Then verify the exact Family channel name and that both radios imported the same key. If it works nearby but fails on your route, treat that part of the route as unverified coverage.

## Unread message reminder

The Pager keeps its last 40 Family messages and last reports for up to 12 peers in its internal storage across ordinary reboots. History is bound to the Family key on this device. It is not transmitted again, and restored rows do not replay alerts. The age of a restored fix may be unknown until the Pager regains GPS time. A factory reset removes the local history.

Unread Family messages remind you every two minutes until you view them in Family chat. A key or wheel action away from the chat does not clear the reminder. A message that arrives in the already-visible chat is marked read when its first line is displayed. Reminders use the current Sound or Vibrate setting and respect mute and Off.

## Emoji in Family messages

While writing a message, tap Space to type a space or hold it for about 600 ms and release to open the emoji strip below the draft. Turn the wheel to browse favorites and the rest of the catalog. Press the wheel or Enter to add the highlighted emoji to the draft, or press Backspace to close the strip. On the confirmation screen, Send starts highlighted. Press the wheel or Enter again to send, or press Backspace to return. Emoji count toward the 200-byte limit, and Backspace in the draft removes the whole emoji.

Porch Radio uses Microsoft's [Fluent Emoji](https://github.com/microsoft/fluentui-emoji/tree/1ffb34c752ecf5d402f04cfb4b392c77f57c54bc) artwork for all 90 emoji. The source archive contains the MIT notice at `firmware/src/graphics/PagerFamilyEmojiArt.LICENSE.md` and the pinned source list in `firmware/bin/pager-family-emoji-sources.json`.

## Find Family and share a fix

To set a local waypoint, open **Reply → Settings → Home → Save current location** with onboard GPS enabled. Confirm with a separate press while a fresh fix is available. Return to **Home** to replace or clear it. Home starts unset the first time you install firmware with this feature. It stays in a versioned local NVS record across reboots and app-only updates. Factory reset clears it. Find Family pins Home above the peer list and calculates straight-line distance and cardinal direction on the Pager. Within about 15 m it shows **Near Home**. If you need to navigate without a usable fix, head to your agreed meetup spot.

Enable the onboard GPS through the Meshtastic app. On each Pager that should share, open **Reply → Share location on send** and turn it on. Sharing starts off and the preference is saved on that Pager. While you prepare a reply, the Pager keeps the receiver awake, records a valid location about every ten seconds, and shows the fix age or that it is looking for one. If a typed message or quick reply enters the radio queue and the Pager has a valid onboard fix no more than two minutes old, it can queue a separate, full-precision Meshtastic position on Family. The fix keeps its original timestamp. Treat Find Family as a last report, not a live position. The map connected to a stock Family radio can display it. Text can still queue when location is off or unavailable. The location status tracks the radio separately from the text and reports local transmission only after the radio confirms it. Reception by another radio remains unconfirmed.

Open **Reply → Find Family** to see the latest accepted report from each sender. The page accepts standard Family positions and the custom records sent by earlier Family Pager builds. With a current onboard GPS fix, it shows straight-line distance and compass direction. Positions older than five minutes and those with **Fix time unknown** are labeled **Last report**. For an untimed position, time since the report arrived gives a lower bound on its age. The cache holds up to 12 senders in memory and clears when the Family channel or key changes, or the Pager restarts. The Pager needs onboard GPS time to check a sender's fix timestamp.

Use an explicit, randomly generated Family key that is unique among the enabled channels. Keep Family MQTT uplink and downlink off on the Pager and keep Family MQTT uplink off on **every other device that holds the key**. A node without the key may still relay ciphertext over the mesh. Stock devices with the key can display and retain Family positions in their maps. The Pager sends its position only through **Share location on send**, and keeps received Family fixes in its own cache. Existing Meshtastic clients can still exchange Family texts.

### Heltec MeshPocket using phone GPS

The HT-298B MeshPocket uses the paired phone for live location. Grant Meshtastic precise location access and keep the phone connected. On iPhone, turn on **Settings → Apps → Meshtastic → Share Location**. On Android, open the main Meshtastic **Settings** tab while directly connected to the MeshPocket. Scroll down to the **App** section and switch on **Provide phone location to mesh**. This section appears only when configuring the local node. [MeshPocket hardware](https://meshtastic.org/docs/hardware/devices/heltec-automation/meshpocket/) · [iPhone setting](https://github.com/meshtastic/Meshtastic-Apple/blob/v2.7.30/Settings.bundle/Root.plist) · [Android settings](https://meshtastic.org/docs/software/android/user/settings-module-admin/#app-settings)

On the MeshPocket, leave **GPS Mode** at **Not Present** and **Fixed Position** off. Enable **Position Flags → Timestamp**. Set **Family → Position Precision** to **32 bits** and turn location sharing off on the other channels. Stock Meshtastic 2.7.1 and later can broadcast positions on a private secondary channel. The radio's **Broadcast Interval** controls how often it sends. The iPhone app supplies a GPS fix timestamp. Android 2.8.5 leaves that field empty, so the Pager shows that sender's report with **Fix time unknown**. [Private secondary channel setup](https://meshtastic.org/docs/configuration/tips/#sharing-location-on-a-private-secondary-channel) · [Position options](https://meshtastic.org/docs/configuration/radio/position/) · [Android position source](https://github.com/meshtastic/Meshtastic-Android/blob/v2.8.5/core/service/src/commonMain/kotlin/org/meshtastic/core/service/PhonePosition.kt)

If Find Family is empty, send a Family text from the MeshPocket to check its radio path to the Pager. Phone GPS updates go to the MeshPocket first. The stock radio then sends its own position broadcast on its schedule. For a short test on stock 2.7.26, set the MeshPocket's **Broadcast Interval** to 60 seconds and leave the paired phone app open. The 2.8 preview firmware can defer stationary updates for hours. With Smart Position enabled, move beyond its configured distance threshold before checking Find Family again. The Pager shows whether it is waiting for a Family report, needs GPS time, or rejected the position. [Stock 2.7.26 scheduler](https://github.com/meshtastic/firmware/blob/v2.7.26.54e0d8d/src/modules/PositionModule.cpp) · [Preview scheduler](https://github.com/meshtastic/firmware/blob/v2.8.0.47db0e3/src/modules/PositionModule.cpp#L568)

## Downloads and advanced installation

The [release assets](https://github.com/EmilyLiepold/kidstastic/releases/latest) include an app-only binary, a full ZIP, and checksums. Use the app-only update on a stock-layout Pager that already runs Meshtastic. For recovery or a clean install, use the official flasher first as described above. If building your own clean-image tooling, the ZIP includes a factory image, LittleFS image, and upstream manifest. The upstream installer also needs its matching `mt-esp32s3-ota.bin`.

The [stock ESP32 update script](https://github.com/meshtastic/firmware/blob/v2.7.26.54e0d8d/bin/device-update.sh) writes the app to `0x10000`. Run it with `-p <port> -f <app-update.bin>` if you prefer the command line.

## Build and validate

Use Bash, Git, and Python 3.12.11 or later. Install the pinned build dependencies in a venv, then build an exact upstream release tag from the repository root.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -r requirements.txt
bash scripts/build.sh v2.7.26.54e0d8d
```

The build target is `tlora-pager-family` and the default output directory is `dist/`. Run `python3 scripts/package.py verify dist` to check the output bundle. It includes `BUILD-PROVENANCE.json`, `SHA256SUMS`, and a corresponding source archive.

The workflow checks GitHub’s latest public non-prerelease daily at 08:23 UTC. It skips rebuilding when a published release already matches the upstream tag and the firmware patch. Meshtastic may call its latest release a beta. Use **Run workflow** with `upstream_tag` to build a specific release, including a prerelease. Pushes to `main` and same-repository pull requests validate against the pinned baseline.

A patch conflict, a failed host test, or an invalid image fails the build before firmware is uploaded. The **Build Family Pager** run logs show the compatibility check, sanitizer-backed host tests, and image verification. Review a failed patch against the new upstream code before updating it.

## Publish a release

Successful scheduled builds from `main` are eligible for automatic release. **Publish Family Pager Release** downloads and verifies the build artifact again before publishing. The release tag includes the Meshtastic tag and the patch checksum prefix, so a published build keeps its own versioned downloads. Each release includes a browser flasher configuration, and each automatic publication updates GitHub’s Latest release.

To publish an existing verified build, open **Actions → Publish Family Pager Release → Run workflow** and enter the numeric run ID from the build’s URL. The source run must be a successful **Build Family Pager** run on this repository’s `main` branch with an unexpired artifact. Pull request builds are excluded.

The host harness exercises the chat controller, RGB565 renderer, and raw Pager keyboard events with fake hardware. It covers channel changes, scrolling and long messages, the emoji picker and UTF-8 editing, send confirmation and router acknowledgments, and notification settings and tone generation. With Clang installed, prefix the build command with `VALIDATE_HOST=1` to run the sanitizer-backed checks during a local build. For a checkout you have already patched and built, run the harness directly.

```sh
SANITIZE=1 bash tests/run.sh /path/to/patched/firmware
```

Set `PAGER_PREVIEW_DIR` to save native 480 × 222 host-rendered PPM frames. The harness also counts the pixel bytes needed to replay those display updates. Run `bash tests/render-bench/run.sh /path/to/patched/firmware` to measure host CPU time for an empty inbox, a 40-message conversation, scrolling, new arrivals, composition, and the emoji picker. Compare runs on the same machine and compiler. The final digest covers color and monochrome screen output.

## Source

The patch is based on Meshtastic firmware v2.7.26.54e0d8d. Each build ships a `family-pager-<tag>-source.tar.gz` archive containing the patched upstream code, submodules, and build scripts. The modifications are distributed under GPLv3. [Upstream release](https://github.com/meshtastic/firmware/releases/tag/v2.7.26.54e0d8d) · [License](LICENSE)
