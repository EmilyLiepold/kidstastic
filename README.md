# A Meshtastic-based family pager

This is a small firmware overlay patch for the LilyGO T-LoRa Pager which makes it substantially more usable for family chatting. Rather than the standard Meshtastic UI, the device opens to a single conversation and cannot send or receive messages outside of that conversation. By default, this is a private channel named 'Family'. The device can be configured by connecting to the standard Meshtastic app.

The use-case here is pretty straightforward: its nice for family to be able to stay in contact in case of emergencies while out and about in the neighborhood. This firmware + the T-LoRa Pager yields a super simple Meshtastic two-way pager that's suitable for kids of any age.

The only exposed configuration on the device is the notification style (off, vibrate, or sound). All other configuration is done in the app. 

Use a stock Meshtastic app to configure the radios and share a `Family` channel with a randomly generated 16- or 32-byte key. Use matching LoRa settings and the same channel key on both radios. Configure quick replies in the app’s Canned Message module. See the [Meshtastic channel guide](https://meshtastic.org/docs/software/android/user/messages-and-channels/).

An unread Family conversation can alert once more after two minutes. A real key press or wheel action dismisses the pending reminder. Messages that arrive while the latest chat is already visible clear the reminder once they are drawn. The repeat uses the current Sound or Vibrate setting and respects both mute and Off.

## Emoji in Family messages

While writing a message, tap Space to type a space or hold it for about 600 ms and release to open the emoji strip below the draft. Turn the wheel to browse favorites and the rest of the catalog. Press the wheel or Enter to add the highlighted emoji to the draft, or press Backspace to close the strip. On the confirmation screen, Send starts highlighted. Press the wheel or Enter again to send, or press Backspace to return. Emoji count toward the 200-byte limit, and Backspace in the draft removes the whole emoji.

Porch Radio uses Microsoft's [Fluent Emoji](https://github.com/microsoft/fluentui-emoji/tree/1ffb34c752ecf5d402f04cfb4b392c77f57c54bc) artwork for all 90 emoji. The source archive contains the MIT notice at `firmware/src/graphics/PagerFamilyEmojiArt.LICENSE.md` and the pinned source list in `firmware/bin/pager-family-emoji-sources.json`.

## Find Family and share a fix

To set a local waypoint, open **Reply → Settings → Home → Save current location** with onboard GPS enabled. Confirm with a separate press while a fresh fix is available. Return to **Home** to replace or clear it. Home starts unset the first time you install firmware with this feature. It stays in a versioned local NVS record across reboots and app-only updates. Factory reset clears it. Find Family pins Home above the peer list and calculates straight-line distance and cardinal direction on the Pager. Within about 15 m it shows **Near Home**. If you need to navigate without a usable fix, head to your agreed meetup spot.

Enable the onboard GPS through the Meshtastic app. On each Pager that should share, open **Reply → Share location on send** and turn it on. Sharing starts off and the preference is saved on that Pager. While you prepare a reply, the Pager keeps the receiver awake and shows the age of a usable fix or that it is looking for one. If a typed message or quick reply enters the radio queue and the Pager has an onboard fix from the last 30 seconds, it can queue a separate, full-precision Meshtastic position on Family. The map connected to a stock Family radio can display it. Text can still queue when location is off or unavailable. The location status tracks the radio separately from the text and reports local transmission only after the radio confirms it. Reception by another radio remains unconfirmed.

Open **Reply → Find Family** to see the latest accepted report from each sender. The page accepts standard Family positions and the custom records sent by earlier Family Pager builds. With a current onboard GPS fix, it shows straight-line distance and compass direction. Positions older than five minutes and those with **Fix time unknown** are labeled **Last report**. For an untimed position, time since the report arrived gives a lower bound on its age. The cache holds up to 12 senders in memory and clears when the Family channel or key changes, or the Pager restarts. The Pager needs onboard GPS time to check a sender's fix timestamp.

Use an explicit, randomly generated Family key that is unique among the enabled channels. Keep Family MQTT uplink and downlink off on the Pager and keep Family MQTT uplink off on **every other device that holds the key**. A node without the key may still relay ciphertext over the mesh. Stock devices with the key can display and retain Family positions in their maps. The Pager sends its position only through **Share location on send**, and keeps received Family fixes in its own cache. Existing Meshtastic clients can still exchange Family texts.

### Heltec MeshPocket using phone GPS

The HT-298B MeshPocket uses the paired phone for live location. Grant Meshtastic precise location access and keep the phone connected. On iPhone, turn on **Settings → Apps → Meshtastic → Share Location**. On Android, open the main Meshtastic **Settings** tab while directly connected to the MeshPocket. Scroll down to the **App** section and switch on **Provide phone location to mesh**. This section appears only when configuring the local node. [MeshPocket hardware](https://meshtastic.org/docs/hardware/devices/heltec-automation/meshpocket/) · [iPhone setting](https://github.com/meshtastic/Meshtastic-Apple/blob/v2.7.30/Settings.bundle/Root.plist) · [Android settings](https://meshtastic.org/docs/software/android/user/settings-module-admin/#app-settings)

On the MeshPocket, leave **GPS Mode** at **Not Present** and **Fixed Position** off. Enable **Position Flags → Timestamp**. Set **Family → Position Precision** to **32 bits** and turn location sharing off on the other channels. Stock Meshtastic 2.7.1 and later can broadcast positions on a private secondary channel. The radio's **Broadcast Interval** controls how often it sends. The iPhone app supplies a GPS fix timestamp. Android 2.8.5 leaves that field empty, so the Pager shows that sender's report with **Fix time unknown**. [Private secondary channel setup](https://meshtastic.org/docs/configuration/tips/#sharing-location-on-a-private-secondary-channel) · [Position options](https://meshtastic.org/docs/configuration/radio/position/) · [Android position source](https://github.com/meshtastic/Meshtastic-Android/blob/v2.8.5/core/service/src/commonMain/kotlin/org/meshtastic/core/service/PhonePosition.kt)

If Find Family is empty, send a Family text from the MeshPocket to check its radio path to the Pager. Phone GPS updates go to the MeshPocket first. The stock radio then sends its own position broadcast on its schedule. For a short test on stock 2.7.26, set the MeshPocket's **Broadcast Interval** to 60 seconds and leave the paired phone app open. The 2.8 preview firmware can defer stationary updates for hours. With Smart Position enabled, move beyond its configured distance threshold before checking Find Family again. The Pager shows whether it is waiting for a Family report, needs GPS time, or rejected the position. [Stock 2.7.26 scheduler](https://github.com/meshtastic/firmware/blob/v2.7.26.54e0d8d/src/modules/PositionModule.cpp) · [Preview scheduler](https://github.com/meshtastic/firmware/blob/v2.8.0.47db0e3/src/modules/PositionModule.cpp#L568)

## Download and update

### Update in your browser

1. Plug your LilyGO T-LoRa Pager into your computer with a USB data cable. Disconnect its USB port in the Meshtastic web client if it is open.
2. Open [Update Family Pager](https://espressif.github.io/esp-launchpad/?flashConfigURL=https%3A%2F%2Fgithub.com%2FEmilyLiepold%2Fmeshtastic-pager%2Freleases%2Flatest%2Fdownload%2Flaunchpad.toml&crossDomain=true) in desktop Chromium, Chrome, or Edge.
3. In **Quick Start**, click **Connect**, select the Pager’s serial port, then click **Flash**.

The bookmark follows the repository’s Latest release. This updates the app partition and keeps the existing Meshtastic settings, including the Family channel. Use it on a T-LoRa Pager that already runs Meshtastic and uses the stock partition layout.

If the port does not appear, hold **BOOT**, tap **RST**, and release **BOOT**. Tap **RST** again after the flash finishes to restart the Pager. [LilyGO download mode guide](https://github.com/Xinyuan-LilyGO/LilyGoLib/blob/master/docs/lilygo-t-lora-pager.md#t-lora-pager-enter-download-mode)

### Firmware files and clean installs

Open **Releases** for a published firmware ZIP or a standalone **app-update** `.bin`. Individual builds are available under **Actions → Build Family Pager**.

The stock ESP32 update script writes the app at `0x10000` and preserves the configuration. With the Pager's USB serial port selected, run it with `-p <port> -f <app-update.bin>`. [Meshtastic ESP32 update script](https://github.com/meshtastic/firmware/blob/v2.7.26.54e0d8d/bin/device-update.sh)

The full ZIP includes a `.factory.bin` image, a `littlefs-*.bin` image, and an upstream `.mt.json` manifest with flash offsets. A clean install using the stock installer also requires `mt-esp32s3-ota.bin` from upstream.

Host tests and ESP32-S3 image checks run automatically. The screen, radio, speaker, and vibration motor still need testing on a physical Pager.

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

Set `PAGER_PREVIEW_DIR` to save native 480 × 222 host-rendered PPM frames.

## Source

The patch is based on Meshtastic firmware v2.7.26.54e0d8d. Each build ships a `family-pager-<tag>-source.tar.gz` archive containing the patched upstream code, submodules, and build scripts. The modifications are distributed under GPLv3. [Upstream release](https://github.com/meshtastic/firmware/releases/tag/v2.7.26.54e0d8d) · [License](LICENSE)
