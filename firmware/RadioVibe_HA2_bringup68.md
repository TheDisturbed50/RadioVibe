## KISS TNC over Bluetooth: received packets now reach the phone

In bringup 67, packets from the phone went out on the air, but packets the radio heard never reached the phone. The
cause: the module passes the radio's data on to a phone only after it's put in its KISS pass-through mode. The stock
firmware does this from its "KISS BLE Mode" menu. RadioVibe now sends the same command (`AT+KISS_DATA=ON`, or
`AT+SPP_DATA=ON` over a classic serial link) once the phone is linked and allowed the Computer link.

**To try it**: set it up as before, connect the phone app, and wait for APRS traffic or have another radio beacon.
Received packets should show in the app.

If they still don't show, open the Bluetooth console on the Firmware page and select Read lines. After the phone
connects, look for `AT+KISS_DATA=ON` in the module's lines (that's the module confirming the mode). If it's missing,
type `AT+KISS_DATA=ON` in the console, select Send, and try again. Please paste the lines back either way.

Also in this release: RadioVibe Web offers only the latest release, and every page's footer links the GitHub
repository, Contributing, and Ko-fi.
