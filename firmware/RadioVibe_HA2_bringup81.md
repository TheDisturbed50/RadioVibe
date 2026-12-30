## Broadcast FM: second try (test build)

On bringup 80 a local station showed no signal at all. The most likely cause: the stock firmware talks to the FM
receiver chip in one particular bus mode, and RadioVibe used another that some versions of this chip don't answer.
This build uses the stock mode.

There's also a new message: if the radio still can't reach the FM receiver, Home shows **"FM receiver not found"**
instead of "Broadcast FM". That tells us whether the chip is answering at all.

**Please check**: tune the VFO to your local station again and tell me which of these you see:
1. The station plays (and how it sounds).
2. "Broadcast FM" with signal strength but no audio.
3. "Broadcast FM" with no signal strength.
4. "FM receiver not found".
