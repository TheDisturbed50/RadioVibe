## Broadcast FM: third try (test build)

Thanks for the "FM receiver not found" report. It narrowed things down: the FM chip wasn't answering at all. Looking
back at the stock firmware, it switches on a separate power line for the FM receiver, which RadioVibe never did. This
build turns that line on whenever you tune into the broadcast band, and off when you leave it.

**Please check** the same way as before: tune the VFO to your local station and tell me which you see:
1. The station plays (and how it sounds).
2. "Broadcast FM" with signal strength but no audio.
3. "Broadcast FM" with no signal strength.
4. "FM receiver not found".
