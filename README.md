# A Meshtastic-based family pager

This is a small firmware overlay patch for the LilyGO T-LoRa Pager which makes it substantially more usable for family chatting. Rather than the standard Meshtastic UI, the device opens to a single conversation and cannot send or receive messages outside of that conversation. By default, this is a private channel named 'Family'. The device can be configured by connecting to the standard Meshtastic app.

The use-case here is pretty straightforward: its nice for family to be able to stay in contact in case of emergencies while out and about in the neighborhood. This firmware + the T-LoRa Pager yields a super simple Meshtastic two-way pager that's suitable for kids of any age.

The only exposed configuration on the device is the notification style (off, vibrate, or sound). All other configuration is done in the app. 

Use a stock Meshtastic app to configure the radios and share a `Family` channel with a randomly generated 16- or 32-byte key. Use matching LoRa settings and the same channel key on both radios. Configure quick replies in the app’s Canned Message module. See the [Meshtastic channel guide](https://meshtastic.org/docs/software/android/user/messages-and-channels/).

## Find Family and share a fix

Enable the onboard GPS through the Meshtastic app. On each Pager that should share, open **Reply → Share location on send** and turn it on. Sharing starts off and the preference is saved on that Pager. While you prepare a reply, the Pager keeps the receiver awake and shows the age of a usable fix or that it is looking for one. If a typed message or quick reply enters the radio queue and the Pager has an onboard fix from the last 30 seconds, it can queue a separate Family position record. Text can still queue when location is off or unavailable. The location status tracks the radio separately from the text and reports local transmission only after the radio confirms it. Reception by another Pager remains unconfirmed.

Open **Reply → Find Family** to see the latest accepted fix from each sender. The page shows fix age and uses your current onboard GPS for straight-line distance and compass direction. Range is hidden when either fix is stale. Received fixes become stale after five minutes. The page can refresh as you walk. The cache holds up to 12 senders in memory and clears when the Family channel or key changes, or the Pager restarts. The Pager needs onboard GPS time to accept a Family fix.

Use an explicit, randomly generated Family key that is unique among the enabled channels. Keep Family MQTT uplink and downlink off on the Pager and keep Family MQTT uplink off on **every other device that holds the key**. A node without the key may still relay ciphertext over the mesh. Family Pager disables stock location broadcasts and replies, including smart broadcasts and fixed or phone-supplied local positions. Its Find Family cache is independent of the stock position database. Only compatible Family Pager firmware displays the private records. Existing Meshtastic clients can still exchange Family texts.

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

The host harness exercises the chat controller and RGB565 renderer with fake hardware. It covers channel changes, scrolling and long messages, emoji, send confirmation and router acknowledgments, and notification settings and tone generation. With Clang installed, prefix the build command with `VALIDATE_HOST=1` to run the sanitizer-backed checks during a local build. For a checkout you have already patched and built, run the harness directly.

```sh
SANITIZE=1 bash tests/run.sh /path/to/patched/firmware
```

## Source

The patch is based on Meshtastic firmware v2.7.26.54e0d8d. Each build ships a `family-pager-<tag>-source.tar.gz` archive containing the patched upstream code, submodules, and build scripts. The modifications are distributed under GPLv3. [Upstream release](https://github.com/meshtastic/firmware/releases/tag/v2.7.26.54e0d8d) · [License](LICENSE)
