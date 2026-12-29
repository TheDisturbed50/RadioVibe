## KISS TNC over Bluetooth (experimental)

A phone APRS app can now use the radio as its KISS TNC through the Bluetooth module. Packets the phone sends go out
on the air from the radio, and packets the radio hears go back to the phone.

How it works: the stock firmware passes KISS bytes through the module as they are, with no wrapper, and RadioVibe now
does the same. A phone link gets the fixed address 02:00:00:49:4D:50, because the module doesn't name a phone's address.

**To try it**

1. Settings > Connections > Bluetooth: Bluetooth **On** and **Computer link On**.
2. Tools > APRS: **KISS on USB On**. The same TNC serves the Programming Cable and Bluetooth.
3. Pair the phone with the radio's module ("Ailunce…") in the app. Use a KISS-over-Bluetooth TNC setting, such as
   APRSdroid's Bluetooth SPP / BLE TNC with the KISS protocol.
4. When the radio asks about the new device, allow it. Then open it under the Bluetooth devices and turn
   **Computer link** on for it.
5. Send a beacon from the app. The radio should transmit it. Packets the radio hears should appear in the app.

If nothing arrives, the Bluetooth console on the Firmware page shows the module's lines (for example
`+IM_BLE_PHONE_CONN`). Please paste them back.
