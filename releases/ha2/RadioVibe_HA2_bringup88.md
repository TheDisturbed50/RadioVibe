## Bluetooth headset audio routing, take 3

Bringup 87 made the headset routing worse, and this fixes it:

- **What went wrong:** 87 gave up asking for the headset's audio after a few tries, even successful ones, so the audio
  stayed on the radio after the first few calls. It also repeated its request while the Bluetooth module was still
  opening the headset's audio, which could close it again.
- **What the radio does now:** the same as the stock firmware. Each time the squelch opens or you transmit with the
  headset's audio closed, the radio asks once to open it. If the headset or module closes it on its own, the next
  transmission or squelch opening brings it back. The audio closes 30 seconds after the last over.
- **APRS channels:** the headset's audio closes as soon as a packet or call ends, so the packet decoder keeps hearing
  weak packets below the squelch, and the headset doesn't hear the hiss.

If routing still misbehaves, open the Debug page right after it happens and send the report. Its Bluetooth log shows
each request the radio sent and what the module answered.
