# RadioVibe HA2 — bringup 64

Firmware: `RadioVibe_HA2_bringup64.bin` (313,512 bytes, sha256 b598958a8feadefc…, commit 633924f). It contains bringups 59–63. Flash it the usual way with the Programming Cable, and update RadioVibe Web together with it (the folder files and `RadioVibe Web.zip` are updated).

This build brings over fixes from upstream RadioFoundry (December 18–29, 2026).

## Radio
- **Each channel's own squelch level** (RadioFoundry #2143). A squelch level stored in a channel used to be ignored. It now applies when the channel loads, in scan, and in dual watch. A channel stored as 0 follows Default squelch, and so does the VFO. Changing the squelch on a channel that has its own level saves it to that channel. **Note:** levels already in your codeplug now take effect, so some channels may open more or less easily than before.
- **APRS messages starting with "ack" or "rej" no longer go missing** (#2179). A message such as "acknowledged" or "rejoin at 5" was taken as an acknowledgement and never showed up, and the sender kept repeating it.
- **A GPS fix that stopped long ago is forgotten** (#1505). After about 25 days a dead fix could look new again and go out in beacons in place of the fixed position.
- **Position format: new "Deg min" choice** (#1901), for degrees and decimal minutes. Settings > Location > Position format now takes effect on the GPS pages, Tools > Position and the APRS packet page.
- **Fixed position altitude** (#1640). Settings > Location > Fixed position has a third row, Altitude, from -500 to 9999 m. Satellite passes need it when there is no GPS. It also appears in the editor under Location > Fixed position (key 0x007A).
- **Six-digit satellite catalog numbers** (#1168). TLEs written in Alpha-5 form (for example A1101 = 101101) now load on the radio and on the Satellites page. Five-digit numbers have run out, so newer satellites need this. Installed satellites are kept.

## RadioVibe Web
- **Refuses a file not built for the HA2.** The firmware page checks that the file is a RadioVibe HA2 image (or the stock Ailunce HA2 firmware) before anything is written. A live update takes RadioVibe images only. The stock firmware goes through the Update mode tab, as before. This follows RadioFoundry #2341, adapted to our page.

## Looked at, not in this build
- **Mute channels outside the radio's bands** (#2264). Upstream's version depends on DMR and trunking changes we don't carry. I'll write an FM-only version for the next build.
- **One LTO partition** (#2250). On the HA2 it made the image 376 bytes *larger*, so it stays off.

## Please check
- A channel with its own squelch level, if you have one, opens at that level.
- Settings > Location > Position format > Deg min: the GPS page shows, for example, 61 13.7747' N.
