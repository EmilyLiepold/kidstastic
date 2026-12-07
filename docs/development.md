# Build and contribute

[Back to the Kidstastic quick start](../README.md)

The default build is the Kidstastic Family interface for LilyGO T-LoRa Pager. The browser updater always installs the latest published firmware, not a Git branch.

## Downloads and advanced installation

The [release assets](https://github.com/EmilyLiepold/kidstastic/releases/latest) include an app-only binary, a full ZIP, and checksums. Use the app-only update on a stock-layout Pager that already runs Meshtastic. For recovery or a clean install, use the official flasher first as described in [Install or update](../README.md#install-or-update). If building your own clean-image tooling, the ZIP includes a factory image, LittleFS image, and upstream manifest. The upstream installer also needs its matching `mt-esp32s3-ota.bin`.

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

The patch is based on Meshtastic firmware v2.7.26.54e0d8d. Each build ships a `family-pager-<tag>-source.tar.gz` archive containing the patched upstream code, submodules, and build scripts. The modifications are distributed under GPLv3. [Upstream release](https://github.com/meshtastic/firmware/releases/tag/v2.7.26.54e0d8d) · [License](../LICENSE)

## Optional stock-UI target and performance tests

The performance changes can also be built with the standard Meshtastic UI. To build the standard interface, activate the same virtual environment and run these commands from this repository:

```sh
git clone --branch v2.7.26.54e0d8d --depth 1 --recurse-submodules --shallow-submodules https://github.com/meshtastic/firmware.git upstream
git -C upstream apply --index ../patches/tlora-pager-family.patch
python -m platformio run -d upstream -e tlora-pager -t mtjson
python scripts/package.py verify-images tlora-pager upstream/.pio/build/tlora-pager
```

The sanitizer suite exercises both keyboard modes, the stock display, ringing tones and node ordering. For a before/after display comparison, save the native frames with `PAGER_PREVIEW_DIR` when running the suite, then pass the two firmware checkouts and `stock-overlay.ppm` to `bash tests/pager-mono/bench.sh`. To time the node database on the same host, run `bash tests/node-db/run.sh BASELINE --bench-reference` and `bash tests/node-db/run.sh CANDIDATE --bench`.

The performance tests also exercise the keyboard’s cold-start interrupt and held-wheel wake, message-history slot ownership, display DMA, sound backpressure and the two-minute Family reminder during ESP32 light sleep. The host harness runs production code with simulated keypad, RTC, display bus and audio descriptors. Use a physical Pager to measure latency, audible clicks and battery current.

To replay every pixel from the Family UI workload through the panel presenter, capture a trace in a directory with 600 MB free. The two checkouts below use the same pinned Meshtastic source. Apply the fork’s `12e3eb7` overlay to the reference and the current patch to the candidate.

```sh
PAGER_PANEL_TRACE="$PWD/panel.raw" SANITIZE=1 bash tests/run.sh /path/to/candidate
bash tests/pager-panel/run.sh /path/to/reference --reference --trace < panel.raw
bash tests/pager-panel/run.sh /path/to/candidate --trace < panel.raw
bash tests/pager-panel/st7796.sh /path/to/candidate --trace < panel.raw
```

## Artwork

Porch Radio uses Microsoft’s [Fluent Emoji](https://github.com/microsoft/fluentui-emoji/tree/1ffb34c752ecf5d402f04cfb4b392c77f57c54bc) artwork. The source archive contains the MIT notice at `firmware/src/graphics/PagerFamilyEmojiArt.LICENSE.md` and the pinned source list at `firmware/bin/pager-family-emoji-sources.json`.
