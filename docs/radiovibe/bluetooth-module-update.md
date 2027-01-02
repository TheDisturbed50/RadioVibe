<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->
# Bluetooth module update mode: the plan

Status: built in bringup 102, not yet tried on a radio ([on-air checks](on-air-checks.md), bringup 102, checks 1 to 3). This is
the plan the mode was built from; how it works is in [bluetooth.md](../spec/bluetooth.md) 7.1. The findings are from
the code before bringup 102 and Retevis's published guide.

## Why

Retevis updates the Bluetooth module from its phone app, over Bluetooth, with no cable
([guide](https://app.retevis.com/app/single/ha2-firmware-update-guide)). The radio only has to keep the module powered
and leave it alone.

| Case before bringup 102 | What `cmd_im` does |
|---|---|
| Update running, module silent (simulated 15 min) | Supply stays on, no commands sent |
| Module restarts by itself (`+IM_READY`) | Set up again, version read again |
| **Radio started with a module that doesn't answer** (an interrupted update) | **Supply off at 4.5 s, on at 4.9 s, off for good at 9.4 s** (`BT_S_ABSENT`), too short to run the update again |
| Phone links while Computer link is on and allowed for it | `AT+KISS_DATA=ON` is sent, and APRS packets share the link |
| Auto power off set (30 min or more) | Can switch the radio off during an update |

## What to build

**Settings > Connections > Bluetooth > Module update**, a page that is available whenever Bluetooth is on, also in the
"No Bluetooth module found" state. While the page is open:

1. The module's supply is on and stays on, whether or not the module answers. No restart, no `BT_S_ABSENT`.
2. Nothing is sent to the module: no session commands, requests, `AT+KISS_DATA` / `AT+SPP_DATA`, KISS frames,
   `AT+BT_CALL` or name. Received lines are still read.
3. Auto power off is held.
4. The page shows the module's version, or "No answer", and the battery level, with a warning below 50 %.

Leaving the page restarts the module (supply off for `BT_IM_CUT_MS`, then the normal start) and reads the version
again. The mode is never stored, so a restart of the radio ends it.

Also show the module's version on the Bluetooth page itself (`hal_bt_status_t.module`, already filled in).

## Where

| Part | File |
|---|---|
| `hold` in `hal_bt_config_t`, set by `bt_apply` | `hal/hal_bt.h`, `core/bt/bt.c` |
| A hold state in the session: supply on, no commands, left only by the user | `drivers/bluetooth/cmd_im/bt_im.h`, `bt_cmdset.h` |
| No requests, audio or stream sends while held | `drivers/bluetooth/bt_dev.c` |
| The page and the version row | `core/ui/ui_bt.c` |
| Auto power off held (`use_tick`) | `core/ui/ui_app.c` |

The AT+ command set keeps its behavior: the page shows only for a command set that says it has the mode. New text goes
into every language catalog the build keeps.

## Tests

- `btImTest`: held with a silent module for 15 min, the supply never drops and no line goes out; held from
  `BT_S_ABSENT`, the supply comes on; leaving the hold restarts the module and reads the version.
- `btDevTest`: no request, audio or KISS byte goes out while held, with a phone linked and Computer link on.
- A `uiFlowTest` flow that opens the page with and without a module.
- On the radio: version before, update from the phone, version after. Then confirm KISS, a headset and a PTT button.

## Open question

Whether PTT and APRS beacons should also be blocked while the page is open. Bringup 102 blocks neither. A transmission beside the module could
disturb the update.
