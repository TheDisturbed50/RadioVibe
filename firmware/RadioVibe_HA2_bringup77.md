## Battery saver levels and a smaller GPS icon

**Battery saver** (Settings > Power saving) now has levels. Between looks, the receiver wakes for 125 ms each time:

| Level | Asleep between looks | Receiver awake |
|---|---|---|
| Off | — | always |
| Low | 200 ms | about 38 % |
| Medium | 400 ms | about 24 % |
| High | 800 ms | about 14 % |

A higher level saves more but can clip the start of a short transmission. A radio that had Battery saver on keeps
Low. RadioVibe Web's editor offers the same four choices. As before, battery saver doesn't run on the APRS frequency
while APRS receive is on, since a sleeping receiver misses packets.

**GPS icon**: now a small map pin (7 pixels wide instead of up to 19). It's hollow while GPS is off, hollow with a dot
while it searches, and solid with a hole once it has a fix. The clock fits next to the icons more often.
