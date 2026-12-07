# Kidstastic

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

The host harness exercises the chat controller and RGB565 renderer with fake hardware. It covers channel changes, scrolling and long messages, emoji, send confirmation and router acknowledgments, and notification settings and tone generation. With Clang installed, prefix the build command with `VALIDATE_HOST=1` to run the sanitizer-backed checks during a local build. For a checkout you have already patched and built, run the harness directly.

```sh
SANITIZE=1 bash tests/run.sh /path/to/patched/firmware
```

## Source

The patch is based on Meshtastic firmware v2.7.26.54e0d8d. Each build ships a `family-pager-<tag>-source.tar.gz` archive containing the patched upstream code, submodules, and build scripts. The modifications are distributed under GPLv3. [Upstream release](https://github.com/meshtastic/firmware/releases/tag/v2.7.26.54e0d8d) · [License](LICENSE)
