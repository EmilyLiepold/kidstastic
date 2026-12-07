# Kidstastic

**Text your kid around the neighborhood without giving them a phone.** Kidstastic turns a **LilyGO T-LoRa Pager** into a two-way pager with one chat called **Family**. Your kid uses the Pager’s keyboard and wheel. You use the Meshtastic app on your phone, paired to a second radio. You don’t need a second Pager.

```text
Kid's Pager  <---- LoRa radio ---->  Adult's radio  <-- Bluetooth -->  Adult's phone
```

Once set up, messages travel by radio. Neither side needs cell service or internet for this setup. Range depends on buildings, terrain, and interference; test where you’ll actually use it.

[**Get started**](#what-youll-need) · [**Open the browser updater**][updater] · [Using Kidstastic](docs/using-kidstastic.md)

## What you'll need

- **For the kid:** a [LilyGO T-LoRa Pager][pager]. This firmware is for that exact model.
- **For the adult:** another [Meshtastic-compatible radio][hardware] for the **same frequency band**, plus a phone running the [Meshtastic app][apps].
- **For installation:** a computer with Chrome, Edge, or compatible Chromium, a USB **data** cable, and internet for the download.

## Install or update

**Pager already runs Meshtastic on its stock partition layout?** Use the Kidstastic updater. It replaces only the app and keeps the radio settings. Back up any settings you need first and keep your channel QR or link private.

**Brand new, other firmware, or unsure about the layout?** Back up existing settings, then use the [official Meshtastic flasher][stock-flasher]. Pick **LILYGO T-LoRa Pager**, install official firmware, and let it boot. A full install can erase settings. Then continue below.

1. Connect the **kid’s Pager** by USB. Close any other flasher or serial app using it. The adult’s radio can stay on regular Meshtastic.
2. [Open the Kidstastic updater][updater]. In **Quick Start**, choose **Connect** and pick the Pager’s USB serial port.
3. In **Select Application**, choose **Kidstastic** (called **Family Pager** on older releases), then choose **Flash**. Leave USB connected until it finishes. Restart the Pager if it doesn’t restart on its own.

The updater installs the [latest published release][release], not a test build from a branch. [USB not showing up?](#if-you-get-stuck)

## Set up the Family chat

Use the Meshtastic app to configure the two radios, one at a time. This is needed once, even if the child will never use the app.

1. **Match the radios.** Set both to the correct **LoRa region** for where you live and make sure the **modem preset** and **frequency slot** match. These radio settings are separate from the chat name.
2. **Create one private channel.** On one radio, add a channel named exactly `Family`, with a new randomly generated key. Share just that channel’s QR code or link privately and add it on the other radio. If the app offers **Add Channels** or **Replace Channels**, choose **Add** to keep your existing channels. Don’t generate a second key. Set **MQTT Uplink** and **Downlink** off for Family on both radios. [Android channel guide][android-channels] · [iPhone channel guide][apple-channels]
3. **Name the radios.** Give them names the child will recognize, like `Parent` and `Pager`. Reconnect the adult’s phone to the **adult’s radio** when you’re done.

Leave **Share location on send** off for the first test. GPS isn’t needed for chat.

## Send your first message

1. Keep the two radios nearby. On the adult’s phone, select **Family** in Meshtastic and send **“Can you see this?”**
2. On the Pager, press the wheel to open **Reply**, choose **Write a message**, type **“Yep!”**, press Enter to review, then choose **Send**.
3. Check that **“Yep!” actually appears on the adult’s phone**. Repeat with the phone locked to make sure alerts come through. Then test both directions on the usual route, not just at home.

**Relayed** means a radio forwarded your message. It doesn’t mean a parent got it or read it. A reply from the parent is the check that matters. Agree on where to meet or which trusted adult to ask if a reply doesn’t come. Kidstastic is not emergency equipment.

## If you get stuck

- **No USB port in the updater:** Try a different data cable or USB port and close anything else using the serial port. If needed, hold **BOOT**, tap **RST**, then release **BOOT**. Reconnect in the updater. [LilyGO bootloader guide][bootloader]
- **No Family chat on the Pager:** Check the spelling and capitalization, that there’s only one enabled `Family` channel, and that it uses a private key.
- **Nothing arrives even nearby:** Check the phone is paired with the adult’s radio, not the Pager. Then recheck the radio band, region, modem preset, frequency slot, and that both radios have the same Family key.
- **Works at home but not along the route:** Treat the failed stretch as outside your verified coverage. Don’t assume that a successful nearby test covers it.

## After the first message

- [Using Kidstastic](docs/using-kidstastic.md): quick replies, emoji, alerts, and optional **Find Family** and **Home**. Location reports are last known spots, not live tracking.
- [Two-day battery test](docs/battery-test.md): measure runtime while checking that messages still get through.
- [Building and contributing](docs/development.md): advanced install, source, tests, and releases.

Kidstastic is an independent project built on [Meshtastic](https://meshtastic.org/) and distributed under [GPLv3](LICENSE).

[pager]: https://meshtastic.org/docs/hardware/devices/lilygo/tpager/
[hardware]: https://meshtastic.org/docs/hardware/devices/
[apps]: https://meshtastic.org/docs/software/
[stock-flasher]: https://flasher.meshtastic.org/
[updater]: https://espressif.github.io/esp-launchpad/?flashConfigURL=https%3A%2F%2Fgithub.com%2FEmilyLiepold%2Fkidstastic%2Freleases%2Flatest%2Fdownload%2Flaunchpad.toml&crossDomain=true
[release]: https://github.com/EmilyLiepold/kidstastic/releases/latest
[android-channels]: https://meshtastic.org/docs/software/android/user/messages-and-channels/
[apple-channels]: https://meshtastic.org/docs/software/apple/user/messages/#channel-qr-codes
[bootloader]: https://github.com/Xinyuan-LILYGO/LilyGoLib/blob/master/docs/lilygo-t-lora-pager.md#entering-download-mode-on-the-t-lora-pager
