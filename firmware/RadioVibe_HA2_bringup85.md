## Broadcast FM start-up fix

Switching to a broadcast FM frequency, either from the VFO or by swapping between VFO and channel mode, could leave the
receiver silent with the meter stuck at -105 dB until you changed the frequency. The FM tuner sometimes misses the
first tune after it powers up. The radio now checks that each tune took and repeats it when it didn't, so the station
should open within about a third of a second.
