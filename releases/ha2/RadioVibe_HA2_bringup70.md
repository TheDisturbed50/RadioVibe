## Channel squelch fixes

**Editor showed the wrong level.** RadioVibe Web's channel Squelch offered 1–21. That's the codeplug's raw value,
which the radio reads as half, so the editor's 2 was the radio's SQ1. It now offers the radio's own levels: Default
and 1–9, matching what the radio shows. Channels already stored show their real level.

**Squelch on the radio.** The channel editor (a channel > Menu) has a **Squelch** row near the bottom, after Battery
saver. Menu steps Default → 1 → … → 9. Default follows the radio-wide squelch.

**Why APRS may open differently since bringup 64:** that release took RadioFoundry's change that makes a channel's
own squelch level count. Before, every channel ran at the radio-wide level. A channel with a stored level now uses
it. Set the APRS channel to Default to get the old behaviour back, or pick a level.
