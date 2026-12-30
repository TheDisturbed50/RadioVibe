## Bluetooth headset audio fixes

Fixes from the first test of headset audio on the air:

- **Audio now reaches the headset reliably.** Before, the radio only remembered that it had asked the Bluetooth module
  to open the headset's audio. If the first request came to nothing, or the module or headset closed the audio by
  itself after an over, the audio stayed on the radio's speaker until you keyed up again. The radio now watches the
  module's actual audio link and asks again every 3 seconds, up to 3 times, until the link matches.
- **No more hiss in the headset on APRS channels.** On an APRS channel the radio keeps its audio line open below the
  squelch so the packet decoder can hear weak packets, and the headset was picking up that hiss. While the headset
  carries the audio, that line is now muted with the squelch closed. On an APRS channel with a headset linked, packets
  too weak to open the squelch won't be decoded.
- **Fewer pops.** The headset's audio link now stays open for 30 seconds after the last audio instead of 5. Each time
  the link opens the headset can pop, so this keeps it open through the pauses in a conversation.
