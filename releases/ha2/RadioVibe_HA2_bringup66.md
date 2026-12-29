# RadioVibe HA2 — bringup 66: Bluetooth bring-up (experimental)

Install it from the Firmware page of [RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/).

This is the first build that drives the HA2's Bluetooth module. It is a bring-up: the module's command set was worked out from what it prints, and parts of it are still unknown. Expect rough edges, and please report what you see.

## Radio
- **Settings > Connections > Bluetooth**: turns the module on and off (the module's power follows the setting), shows how many devices are connected, and has *Pair a device* (headsets), *Pair a PTT button* (Bluetooth Low Energy PTT buttons), *Paired devices* and *Disconnect all*.
- **PTT from Bluetooth**: a paired PTT button keys the radio while held (or toggles, if you choose that on the device's page). A headset's button keys the radio too.
- **Not yet**: headset audio (received audio stays on the radio's speaker and the radio's microphone transmits), KISS to phone apps, and setting the module's name. A phone can connect to the module, but its data isn't read yet.

## RadioVibe Web
- **Bluetooth console** (Firmware page, under the log): choose the port, type one AT command (for example `AT+GMR?`) and select **Send**. The log shows the command and the module's replies. **Read lines** shows the latest lines without sending anything.

## Please check
1. Settings > Connections > Bluetooth shows *Bluetooth: On* and, after a few seconds, the module's state (not "No module").
2. In the Bluetooth console, `AT+GMR?` answers with `+IM_VERSION:...`.
3. *Pair a PTT button* with a Bluetooth PTT button nearby: it appears, connects, and keys the radio.
4. *Pair a device* with a headset in pairing mode: it appears in the list. Connect it and press its button.
5. Turn Bluetooth off, then on again: the radio keeps working, and the module comes back.

If something doesn't work, copy the log from the Firmware page (Query device, then the Bluetooth console lines) into a report.
