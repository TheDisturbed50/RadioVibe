## Bluetooth Computer link is remembered

KISS TNC over Bluetooth now works both ways (confirmed on bringup 68). The Settings > Connections > Bluetooth >
**Computer link** switch used to go back to Off at every power-on. That was a safety default from RadioFoundry,
because other Bluetooth modules give a paired device most of the debug link. On the HA2, the module's data link
carries only KISS frames, so the radio now remembers the switch.

**To check**: turn Computer link on, power the radio off and on, and confirm it's still on. The phone's KISS link
should work without touching the menu.
