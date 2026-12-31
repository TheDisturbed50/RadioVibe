## Spectrum analyzer fix

- **Spectrum analyzer:** bringup 94 showed every step at the floor (-128 dBm) on both bands. Each step now uses the same
  receiver setup as normal listening and waits for the signal reading to settle before reading it. Expect a full
  sweep about every half second at the default bar width.
- Everything from bringup 94 is included: the spectrum analyzer, the dual watch PTT badge beside the frequency, Low
  battery warning Off, and the Codeplug Editor layout.
