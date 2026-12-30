## Battery saver click fix (test build)

Your video showed the clicks lining up with Battery saver exactly. They come in pairs 124 ms apart, which is the
receiver's listening window, and the gap between pairs is 200, 400 or 800 ms depending on the level. So the radio
clicked each time the receiver went to sleep and each time it woke up.

The old sleep powered the radio chip down and switched off the receiver's front end, then retuned on every wake.
This build only idles the chip's receive circuits, and the chip's power, tuning and front end stay on. That should
remove the step in the supply that was most likely being heard.

**Please check**: with Battery saver on Low, Medium and High on a quiet channel, the clicking should be gone. Let me
know if any remains. Each sleep now saves somewhat less than before, so if the clicks are gone, we can try adding
back parts of the deeper sleep one at a time.
