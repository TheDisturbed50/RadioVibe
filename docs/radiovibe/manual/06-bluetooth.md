<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# 6. Bluetooth

![The Bluetooth page](images/bluetooth.png) ![Searching for devices](images/bluetooth-pair.png) ![A paired device](images/bluetooth-device.png)

Everything is in **Settings > Connections > Bluetooth**. To turn Bluetooth on or off quickly, press **\*** then **5**.

## Pairing

1. Put the headset, car kit or PTT button in pairing mode. For a phone, open its Bluetooth settings.
2. Choose **Pair a device** on the radio, or **Pair a PTT button** for a button without sound.
3. Choose the device in the list.

If the device asks for a PIN, use the one on the radio's **Pairing PIN** row. The radio remembers up to 8 devices.

## Headsets

When a headset is connected, its speaker and microphone take over from the radio's. Turn on **Radio speaker too** to hear
both. Bluetooth headsets use their phone call mode with the radio, so music from FM Radio sounds like a phone call. Plug
in wired earphones for better sound.

The headset's own volume keys set its loudness. **Headset mic level** and **Headset volume** are gray because the HA2's
Bluetooth module doesn't have them.

## PTT buttons

**PTT button press** chooses how a wireless button works:

- **Hold** transmits while the button is held.
- **Toggles** starts with one press and stops with the next. Check the screen, because the radio keeps transmitting until
  you press again or the [time-out](04-scan-and-tones.md#transmit-time-out) ends the transmission.

## Paired devices

Open a device in **Paired devices** to change what it may do.

| Row | What it does |
|---|---|
| Connect / Disconnect | Connects or disconnects now |
| Auto connect | Connects whenever the device is near |
| Audio | Uses the device's speaker and microphone |
| PTT and keys | Accepts the device's buttons |
| Computer link | Carries APRS packets for an app ([how](05-aprs.md#phone-and-computer-apps)) |
| Forget | Removes the device |

## Updating the Bluetooth module

The module has its own software, which Retevis updates from its phone app. Not yet checked on a radio.

1. Charge the radio to at least 50 %.
2. Open **Settings > Connections > Bluetooth > Module update**, and leave this page open. **Module version** on the
   Bluetooth page shows what the radio has now.
3. Run the update in the Retevis app. Don't transmit or turn the radio off until the app says the update is complete.
4. Press **Exit**. The module restarts, and its version is read again.

---

Previous: [5. APRS and GPS](05-aprs.md) · [Contents](README.md) · Next: [7. Tools](07-tools.md)
