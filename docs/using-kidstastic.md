# Using Kidstastic

[Back to setup](../README.md) · [Latest public release](https://github.com/EmilyLiepold/kidstastic/releases/latest)

Start by getting texts through both ways. Try the extras below one at a time. The browser updater installs the latest public release; later features such as adjustable brightness, repeat-until-read, and reboot history may be available only in newer builds.

## Reply without opening a phone

| To do this | On the Pager |
| --- | --- |
| Read the conversation | Turn the wheel to scroll. |
| Write a reply | Open **Reply → Write a message**. Type it, press Enter to review, then choose **Send**. |
| Send a preset | Open **Reply → Quick reply**. An adult can set up the options in the Pager’s [Canned Message module](https://meshtastic.org/docs/configuration/module/canned-message/). |
| Add an emoji | In your draft, hold Space briefly and release. Turn the wheel to choose; press the wheel or Enter to insert. Backspace closes the picker without inserting. |
| Change alerts | Open **Reply → Notifications** and choose **Sound**, **Vibrate**, or **Off**. A supported unread reminder sounds after about two minutes; newer builds repeat until the unread messages are shown. |
| Change brightness | On builds with this option, open **Reply → Settings → Brightness**. Low is forced below 40% battery. Outdoor can step down near Home or after three hours without detected movement. |

Text and emoji share the draft’s 200-byte limit. A relay indicator is not a read receipt. If it matters that someone got the message, ask them to reply.

## Find Family and Home

1. **Start with GPS outdoors.** Enable the Pager’s onboard GPS in Meshtastic. On the Pager, keep **Reply → Find Family** open under a clear sky for the first fix. It can take a few minutes.
2. **Save Home if useful.** On the Pager, open **Reply → Settings → Home → Save current location** with a fresh fix. Confirm the save. Use the same menu to replace or clear Home. This is a local waypoint; Kidstastic doesn’t send it to the group.
3. **Decide which radios should share their location.** On a Pager, open **Reply → Share location on send** and turn it on. It starts **Off**. A Family text can go through even when there’s no recent fix. A supported fix carries the time it was taken, which can be earlier than the text.
4. **Send a Family text and check the other radio.** In **Find Family**, a peer’s last reported spot isn’t where they necessarily are now. Use the age and treat the straight-line distance and bearing as clues, not directions along streets or a substitute for your fallback plan.

### Keep locations on the Family channel

- Keep a unique random key on `Family`, and keep the QR code or link private. Anyone with it can read the channel.
- Disable **MQTT Uplink** and **Downlink** on Family on all radios that hold the key if you want Family traffic to stay off MQTT.
- On public channels, set **Position Precision** to **Off / 0** on radios you don’t want broadcasting a position there. You can leave GPS enabled for local use. Check with a separate radio that has only the public channel before relying on the setup.
- Newer Pager builds keep up to 40 messages and 12 peers’ last reports locally through a normal reboot, bound to the configured Family key. That does not recover history lost on earlier builds, and a factory reset clears it. Old alerts don’t replay. A restored fix can show an unknown age until GPS time is available.

### Optional: Heltec MeshPocket with phone GPS

The HT-298B MeshPocket uses the nearby, paired phone for a location. Grant the Meshtastic app precise location permission. On iPhone enable **Settings → Apps → Meshtastic → Share Location**. On Android, while connected to the MeshPocket, open the main Meshtastic **Settings → App → Provide phone location to mesh**. [MeshPocket hardware](https://meshtastic.org/docs/hardware/devices/heltec-automation/meshpocket/) · [Android app settings](https://meshtastic.org/docs/software/android/user/settings-module-admin/#app-settings)

On the MeshPocket, leave **GPS Mode: Not Present** and **Fixed Position** off. Under **Position Flags**, enable **Timestamp**. Allow position precision only on the private Family channel (32 bits for the full configured precision); check every other channel is Off / 0 if you don’t want it carrying a fix. Disable Family MQTT as above. The stock radio sends positions on its own schedule; it doesn’t send one just because the phone acquired a new fix. Untimed reports can appear as **Fix time unknown**. [Private secondary-channel setup](https://meshtastic.org/docs/configuration/tips/#sharing-location-on-a-private-secondary-channel) · [Positional settings](https://meshtastic.org/docs/configuration/radio/position/)

If the Pager shows no locations, first verify a Family text goes both ways. Then check that the phone is still providing location to the MeshPocket, the Family channel allows positions, and the receiving Pager has GPS time.
