# RadioVibe HA2 — bringup 65

Install it from the Firmware page of [RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/): the latest release is already selected.

## Radio
- **Ultra High is "UH" on the screen, and never a default.** Settings > Talk & listen > Default power now offers Low, Medium and High, and High is the default (it was Low). A channel set to Default therefore never transmits on Ultra High. To use UH, set it on the channel or step to it with the Power quick tile. If your radio's default power was Ultra, it now reads High.
- **Send APRS beacon on a key.** Settings > Keys (and the side keys in the codeplug editor) offer *Send APRS beacon* for a press or a long press. It does the same as Tools > APRS > Send position now.
- **Storage page.** Settings > Advanced > Storage shows a bar of the radio's flash (boot, firmware, free room for later firmware, data), with the sizes, then how many channels, zones and satellites are stored against what the radio can hold.
- **APRS receive gain halved.** The decoder's input gain is x8 (was x16). Reports from bringups 58 and 63 showed about 14 % of a strong packet's samples clipping.

## RadioVibe Web
- The editor names the top power level *Ultra High*, and its Default power list stops at High.

## Please check
- A strong local APRS station still decodes, and weaker ones decode as well as before or better.
- A side key set to Send APRS beacon sends a beacon (the radio says "Sending position").
- Settings > Advanced > Storage shows your channel and zone counts.
