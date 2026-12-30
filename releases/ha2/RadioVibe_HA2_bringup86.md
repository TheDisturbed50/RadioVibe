## Bluetooth headset audio (first test)

A Bluetooth headset linked to the radio now carries its audio:

- **Receiving:** when the squelch opens, the radio asks the Bluetooth module to open the headset's audio, the same way
  the stock firmware does. The radio's own speaker goes quiet while the headset plays, unless **Settings > Bluetooth >
  Radio speaker too** is on.
- **Transmitting:** with a headset that has a microphone, the radio uses the headset's microphone and mutes its own.
  Headphones without a microphone leave the radio's microphone on.
- The headset's audio stays open for 5 seconds after the last over, so a quick reply doesn't wait for it to reopen.
  The first words after a long quiet spell may be clipped while the link opens.

**Headset mic level** and **Headset volume** are dimmed for now, because the module's range for them isn't known yet.

This hasn't been tested on the air yet. If the headset stays silent, or the radio's speaker cuts out with nothing in
the headset, please report what you heard.
