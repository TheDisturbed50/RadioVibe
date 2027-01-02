<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# 5. APRS and GPS

APRS shares positions and short messages on one frequency. An amateur radio license is needed to transmit.

## Setting up

1. Set **Settings > My radio > Radio name** to your callsign. APRS uses the first word of the name.
2. Open **Tools > APRS** and choose your region on the **Frequency** row.
3. Wait for a GPS position, or set one in **Settings > Location > Fixed position**.
4. Choose **Send position now** to send one beacon.

![The APRS page](images/aprs.png)

| Region | Frequency |
|---|---|
| North America | 144.390 MHz |
| Europe | 144.800 MHz |
| Australia | 145.175 MHz |
| New Zealand | 144.575 MHz |
| Japan | 144.660 MHz |
| China | 144.640 MHz |
| Custom | The one you type |

> APRS packets are received only while the radio is on the APRS frequency. Make a channel for your region's frequency and
> stay on that channel, or use dual watch.

## The APRS page

| Key | Row | What it does |
|---|---|---|
| 1 | Send position now | Sends one beacon |
| 2 | Automatic beacons | Sends beacons by the interval or SmartBeaconing |
| 3 | Frequency | Your region's frequency |
| 4 | Power | The channel's power, or a level for beacons only |
| 5 | Path | The digipeater path. WIDE1-1,WIDE2-1 suits most places |
| 6 | Interval | Off, or 1 to 30 minutes between beacons |
| 7 | SmartBeaconing | Sends more often when you move fast or turn |
| 8 | KISS on USB | Connects APRS programs ([below](#phone-and-computer-apps)) |
| 9 | Stations heard | Who was heard, how far away and when |
| 0 | Mute APRS audio | Silences the sound of packets |
| | Digipeater | Repeats other stations' packets. Not yet checked on the air |
| | Monitor Mode | Shows each packet as it arrives |
| | Monitor popup | How long a packet stays on the screen |
| | Packet log | The last 16 packets |
| | SSID | The number after your callsign. Menu steps up, and a long press steps down |

Leave the **Digipeater** off unless you know your area needs one. **Fill-in** answers WIDE1-1 only, which is right for a
home station. **Wide** is for high sites.

## Stations and packets

![A packet with its compass](images/aprs-packet.png) ![A station's page](images/aprs-station.png)

With **Monitor Mode** on, each packet opens its own page with the distance, the bearing and a compass. The compass shows
north at the top, not the way you are facing. **Up** and **Down** show the rest, and **#** answers the sender.

**Stations heard** lists the stations. Open one to send a message or see its details. With Monitor Mode on, the page also
offers to mute a station that sends too often.

## Messages

![The message list](images/aprs-messages.png) ![A conversation](images/aprs-chat.png)

Open **Messages** from the main menu. Each conversation shows both sides. In a conversation, **Menu** writes a reply, and
**#** shows more.

To write to someone new, choose **New APRS message**, choose a contact or type a callsign, then choose a quick reply or
**Write**.

| Status | Meaning |
|---|---|
| sending | Waiting for the other station's answer. The radio tries again at 30, 60 and 120 seconds |
| delivered | The other station confirmed the message |
| no reply | No confirmation came. The message may still have arrived |
| refused | The other station rejected the message |

The radio keeps the last 12 messages received, 8 sent and 8 group messages. They are cleared when the radio is turned off.
Add up to 16 contacts and 6 quick replies in the **APRS** tab of the Codeplug page. Messaging between two stations is not
yet checked on the air.

## Phone and computer apps

The radio can be the modem (a KISS TNC) for APRS apps such as APRSdroid, over Bluetooth.

1. In **Tools > APRS**, turn on **KISS on USB**. The same switch covers Bluetooth.
2. In **Settings > Connections > Bluetooth**, turn on **Computer link**.
3. [Pair the phone](06-bluetooth.md#pairing), then open the phone in **Paired devices** and turn on its **Computer link**.
4. In the app, choose a Bluetooth KISS TNC and pick the radio.

Keep the radio on the APRS frequency. The app's packets are transmitted under the callsign that is set in the app.

## GPS

![GPS status](images/gps.png) ![GPS sky](images/gps-sky.png)

**Tools > Position** has four pages: 1 Status, 2 Sky, 3 Signal and 4 Grid. Go outdoors for the first position after
power-on. The GPS also sets the clock. Turning the GPS off saves battery: press **\*** then **6**.

**Settings > Location** has the coordinate format, the time zone and a fixed position for a radio that stays in one place.

---

Previous: [4. Scan, dual watch and tones](04-scan-and-tones.md) · [Contents](README.md) · Next: [6. Bluetooth](06-bluetooth.md)
