<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioFoundry Authors -->
# Bluetooth

One stack for every radio with a Bluetooth module: one device layer (`drivers/bluetooth`), a command set per module
type (the AT+ command set), a board port per radio, a core service (`core/bt`)
and one settings menu. Which radios have a module, and which parts each builds:
[feature-matrix.md](../feature-matrix.md). PTT, keys and the module's start-up session are in
[radio-features.md](radio-features.md) 3.8.

| Switch | What it adds |
|---|---|
| `CONFIG_BT` | The driver, the core service, pairing, the paired list, PTT and keys, the menu |
| `CONFIG_BT_AUDIO` | Hands-free audio (section 5) |
| `CONFIG_BT_HOSTLINK` | The host link over the module's serial link (section 6) and the raw AT bring-up tools ([debuglink.md](debuglink.md) 3.32). Off by default |
| `CONFIG_BT01` | The BT01 speaker microphone's protocol (section 8) |

## 1. Layers

```
core/bt, core/ui/ui_bt.c        paired list, settings, menu
        |  hal_bt_t (board.bt)
drivers/bluetooth/bt_dev.c      device layer: lock, session timing, requests, audio route,
        |                       PTT and keys, speaker mic, host stream, raw log
        |  bt_cmdset_t (bt_cmdset.h)            bt_port_t (bt_dev.h)
drivers/bluetooth/cmd_<name>/   command set:          boards/<radio>/bt_*.c   board port:
                                parser, session,                              UART, supply, detect,
                                requests, framing                             audio route, lock
```

| Layer | Where | Job |
|---|---|---|
| Shared state | `drivers/bluetooth/bt_state.h`, `bt_peer.h` | `bt_t`: links, scan list, PTT, keys, replies, the payload in progress; the device kinds. Pure, host-tested |
| Command set interface | `bt_cmdset.h` | `bt_cmdset_t`, the session's states and timing, the request queue helpers, the send parts |
| Device | `bt_dev.c`, `bt_dev.h` | Polled from the key scan; gives `board.bt` (`hal_bt_t`). The same for every module |
| Stream | `bt_stream.h` | The host link's bytes over the module's data link (section 6) |
| Speaker microphone | `bt_spkmic.h` | An accessory's binary protocol over the data link: one implementation per build, `bt_spkmic_bt01.c` for the BT01 (section 8) |
| AT+ command set | `cmd_at/`: `bt_at.h`, `bt_at_session.h`, `bt_at_ctl.h`, `bt_cmd_at.c` | Parser, session ([radio-features.md](radio-features.md) 3.8), requests and tunnels for an AT+ module |
| Board port | `boards/<radio>/bt_*.c` | The UART, the supply, the audio route: `bt_port_t` |
| Service | `core/bt` | The paired list, the user's settings, naming the module |
| Menu | `core/ui/ui_bt.c` | Settings > Connections > Bluetooth (section 7) |

A board lists its module's command set directory in `board.mk` (`BOARD_DIRS += drivers/bluetooth/cmd_at`) and defines
its port as `const bt_port_t bt_port`, which names the command set (`.cmdset = &bt_cmdset_at`). Only that command set
is built; nothing selects one with `#if`. The port is a constant the link resolves, so the calls through it and the
command set's table compile to direct calls.

### 1.1 The command set interface

`bt_cmdset_t` (`bt_cmdset.h`) is a const table of what the device layer can't know about a module:

| Member | Job |
|---|---|
| `lacks` | What the module can't do (`HAL_BT_CAP_*`): those `hal_bt_t` calls answer false and the menu dims their rows |
| `audio_by_module` | The module opens its audio link itself: the audio route follows the module's link, not the radio's audio |
| `name_default` | How the module's own name starts, so the core can name the module (section 3.1) |
| `line_end` | What ends a typed bring-up line (`hal_bt_t.at`) |
| `reply_end` | What follows a host stream chunk (NULL: nothing) |
| `init` | The state at start, from the board's detect line |
| `byte`, `error`, `stall` | The parser: each received byte, a UART error, a payload or line that stopped (`error` and `stall` may be NULL for the shared ones; one of its own calls `bt_error`, which lets go of a held PTT) |
| `ptt` | PTT from the parsed state (NULL: the shared rule) |
| `tick` | The session, when it may act: the next command and the supply (`bt_do_t`) |
| `request` | While on: the next request line, one at a time |
| `frame` | A command line as the module takes it, in parts (NULL: as it is) |
| `ask` | A request (`BT_ASK_*`): search, connect, disconnect, name, PIN, levels, audio, set-up |
| `data_ready` | Whether a payload can go to the peer now: now, later, or not on this link |
| `data_head` | A payload's header, for the speaker microphone or the host stream (NULL: payloads go raw) |
| `diag` | Extra diagnostics (module version, board version, APRS counts) |

The device layer holds the lock, the session's quiet rule (no command while an audio path is live, and for 3 s
after), the request pacing (one line per 250 ms or per answer), the audio route, PTT and keys, the speaker
microphone, the host stream and the raw log. A command set keeps its own state in its `.c` file.

### 1.2 Adding a module

1. Make `drivers/bluetooth/cmd_<name>/` with the parser as a pure header that fills `bt_t` (links, scan list, PTT,
   replies; a peer's payload through `bt_data_byte` and `bt_data_end`), the session and requests, and
   `bt_cmd_<name>.c` with `const bt_cmdset_t bt_cmdset_<name>`.
2. Set `lacks` for what the module can't do, so the menu and the core need no change.
3. Add the parser's host test (`tests/host`), and a `btDevTest` build over the new command set.
4. A board with the module adds the directory to `BOARD_DIRS` and names the command set in its `bt_port`.
5. Add a section here for the module's framing, events and session.

Everything that talks to the module runs in the key scan's task. Other tasks queue a request and read copies taken
under the port's lock. Commands go out only while no audio path is live, as for the session.

The service (`core/bt`) runs on the housekeeping task, beside the settings' saves: `bt_tick` once a second, and the
paired list's changes the UI asks for as a storage job (`storage_job_post`), so the UI task never waits for a flash
write. The UI reads the lists and the status from its own task.

## 2. Transports

A board port gives `bt_port` (a `bt_port_t`): the command set, a gather send (`send(parts, count)`, at most 255 bytes, no copy into a frame
buffer), the supply switch, the audio route and the session's step list. The module sits on a UART of its own, or
behind an option board that relays its text.

An option board takes the bytes A5 5A as a frame start wherever they are: a text frame to the module that holds the
pair is lost, with no OK or ERR from the module. A lone A5, a lone 5A, 5A A5 and A5 A5 pass. Such a port sets
`no_a55a`, and the stream ends a chunk right after an A5 that a 5A follows, so the 5A starts the next tunnel send
(section 6). Every host link protocol goes through the stream. The BT01 answers (section 8) never hold the pair.

A module that is only a Low Energy serial bridge (no commands: a peer links to it by itself and its bytes pass as
they are) skips the device layer. Its board gives `hal_bt_t` itself: the stream (section 6) over the module's UART, and
`serial_only` set, so the scan, pairing, name and PIN calls answer false and the menu dims their rows (section 7).

An AT+ module has two tunnels for a peer's bytes:

| Tunnel | In | Out |
|---|---|---|
| Classic serial link | `+ADATA:<ch>,<len>` CR LF, then len bytes | `AT+ADATA=<ch>,<len>` CR LF, then the bytes |
| Low Energy serial service | `+DATA:<ch>,<len>` CR LF, then len bytes | `AT+DATA=<ch>,<len>` CR LF, then the bytes |

Payloads are read by count, never by line ends: a payload may hold CR LF. A payload that stalls 100 ms is dropped (section 6). An answer goes out in the tunnel the last
payload came in, so the same code serves a peer on either. A Low Energy serial link reports `+CONN:<address>,SPP`
and `+DISC:<address>,SPP`: these mark the data link up and down and leave other links alone. A module may report an
address with its bytes in reverse order.

### 2.3 The +IM_ module

A second AT dialect (`drivers/bluetooth/cmd_im`): commands are `AT+` lines and the module answers and reports with
`+IM_` lines. The board switches its supply; the session turns it on with the user's setting and off without it.

| Step | Sent | Answer |
|---|---|---|
| Start | supply on | `+IM_READY` within 3 s; else `AT+GMR?` three times, then one restart, then absent |
| Set-up | `AT+GMR?`, `AT+BLE_LOCAL?`, `AT+CONN_STATE?` | `+IM_VERSION:<text>`, `+IM_BLE_LOCAL=<address>`, `+IM_CONN_STATE:...` |
| Search | `AT+BT_SCAN=ON` | `+IM_EARDEV:<12 hex>,<name>` per device, `+IM_BT_SCAN_STOP` |
| PTT search | `AT+BLE_MASTER=ON`, `AT+BLE_SCANATCN=ON`, `AT+BLE_SCAN=ON` | `+IM_BLE:<12 hex>,<name>` per device, `+IM_SCAN_RING_STOP` |
| Link | `AT+EAR_CONN=<12 hex>` or `AT+RING_CONN=<12 hex>` | `+IM_BT_EAR_CONN` or `+IM_BLE_RING_CONN` |
| End | `AT+BT_DISCN` or `AT+BLE_DISCN` | `+IM_BT_DISCN` or `+IM_BLE_RING_DISCN` |
| PTT | | `+IM_EAR_PTT_KEYDOWN` / `KEYUP` (headset), `+IM_RING_PTT_KEYDOWN` / `KEYUP` (PTT button) |
| Name | `AT+WRITE_NAME=<name>` | none known: the name shown is the one written |
| Headset audio | `AT+BT_CALL=ON` once as the radio's audio starts (the squelch opens, a transmission) with the link down, not within 2 s of the last; `AT+BT_CALL=OFF` once as the radio's audio ends (no hold, as the stock firmware), with the link up or asked for | `+IM_SCO_CONN` when the audio link is up, `+IM_SCO_DISCN` when it ends (the module or the headset can end it by itself) |

The module's audio lines are wired to the radio's audio output and microphone input, so the board only silences the
radio's own speaker and microphone while the headset carries them (`bt_port_t` route, which follows `+IM_SCO_CONN`).
As the stock firmware does, the radio's speaker and microphone give way to a linked headset whether or not its link is
up yet (`bt_port_t` route: the speaker while the headset has one, unless **Radio speaker too**; the microphone while
transmitting). The module's input takes the radio's audio output as it is, so while the link is up the board mutes
that output with the squelch closed; with the link down, a packet decoder has its audio below the squelch. Broadcast FM
opens the link too and reaches the headset, at the hands-free link's voice quality: the module offers no music
profile. The
levels (`AT+MICGAIN`, `AT+SPKGAIN`) are not offered: their range is not known.

The link lines name no address: a link takes the address of the last connect of its kind, else the all-zero address
(a device the module linked by itself). One headset and one PTT button link at a time. The module offers no PIN.

**A phone's KISS link.** A phone's link is reported (`+IM_BLE_PHONE_CONN`, `+IM_BT_PHONE_CONN`; `+IM_BLE_PHONE_DISCN`,
`+IM_BT_SPP_DISCN` when it ends), and its data comes through the module as it is: KISS frames between the module's
lines, both ways, with no header. This is what the stock firmware (V1.00.07.007) does: it gives every received byte
to its line parser and to its KISS decoder, and sends its KISS frames to the module raw. The module passes the
radio's bytes on to the phone only in its pass-through, which the stock firmware turns on from its menu with
`AT+KISS_DATA=ON` (KISS BLE mode) or `AT+SPP_DATA=ON` (KISS TNC mode, a classic serial link), and off with `=OFF` at
its start; the module echoes the line. A phone's frames reach the radio either way (bringup 67 sent frames but
received none).

| Received | Here |
|---|---|
| A FEND (0xC0) where a line would start | A frame: its bytes go to the data link (the host link's KISS TNC) up to the FEND that closes it, none to the lines. A frame with no byte for 1 s is dropped |
| A phone's link (a frame with no link line before it counts as a Low Energy link) | The data link is up, and one FEND goes to the host link so the radio's received packets go to the phone before it sends a frame |
| The phone allowed the Computer link | `AT+KISS_DATA=ON` (Low Energy) or `AT+SPP_DATA=ON` (classic) to the module, once a link |
| Its echo, `AT+KISS_DATA=ON` / `AT+SPP_DATA=ON` | The pass-through is on (`=OFF`: off) |
| A phone's link ends | The data link is down |

The dialect names no address for a phone, so its data link goes by the address `02:00:00:49:4D:50`: that is the
device the user allows the Computer link (section 6), one phone at a time. The KISS TNC needs the APRS KISS setting
on, Bluetooth's Computer link on, and the Computer link allowed for that device.

## 3. Devices and the paired list

A device's kind (`hal_bt_kind_t`) comes from the class it advertises when found, or the profile the module names
when it links, or its first payloads (a speaker microphone's hello, a phone app's query). The kind sets what the
device does and which settings apply. Kind names are a table in flash.

| Kind | Carries |
|---|---|
| PTT button | PTT (Low Energy) |
| Headset | Hands-free audio both ways; its button is PTT. The module's button line names no device, so it counts only while one device with hands-free audio is linked. With more than two such devices linked beyond the paired ones at once, it stays off until every hands-free link ends or Bluetooth restarts |
| Car kit | Hands-free audio both ways |
| Headphones | Received audio |
| Speaker mic | PTT and keys in the serial tunnel, audio hands-free |
| Phone or computer | An app's PTT, the host link |
| Device | Unknown class, or a data link whose payloads have not told the kind yet: never audio, and PTT and keys or the host link only when the user allows them. The module may link such a device by itself (a hands-free link it made on its own); it never takes the speaker or the microphone |

The paired list keeps 8 devices in the codeplug settings area (keys 0x1E00 + slot,
[codeplug-settings.md](codeplug-settings.md)), so it costs no RAM: kind, address, the device's choices (section 3.1),
name ([codeplug-settings.md](codeplug-settings.md) has the bytes). A device goes on the list when the user pairs it
(section 3.1); a full list drops the oldest. A scan keeps the 4 strongest devices found. A record from before the
choices takes its kind's defaults. A paired device's record takes a newer name and a known kind when the device
links; an unknown kind never replaces a known one, and a device paired while the kind was unknown adds the kind's
defaults to the device's choices once the kind is known. The record is written only when one of them changed.

The module keeps its own pairing keys and reconnects to the devices it paired with by itself. The paired list is
what the menu shows and what Connect and Forget act on.

### 3.1 What each device may do

Every linked device starts with nothing: no audio, no PTT, no host link. The core (`core/bt`) tells the driver what
each device may do (`hal_bt_t.allow`, `HAL_BT_USE_*`), and the driver ignores the rest.

What ends PTT is in [radio-features.md 3.8](radio-features.md).

| Choice | Lets the device |
|---|---|
| Audio | Take the radio's audio and microphone (hands-free) |
| PTT and keys | Key the radio: the PTT button, a headset's button, a speaker microphone's PTT and keys, an app's PTT |
| Computer link | Use the host link (section 6), while the menu's **Computer link** is also on |
| Auto connect | Be linked when the module comes on: one device at a time, 6 s apart; a PTT button only while no other PTT button is linked |

| Kind | Defaults | Auto connect |
|---|---|---|
| PTT button | PTT and keys | On |
| Headset, Speaker mic | Audio, PTT and keys | On |
| Car kit, Headphones | Audio | On |
| Phone or computer | PTT and keys | Off |
| Device (unknown) | None | Off |

A menu offers only what the kind can do; an unknown kind offers PTT and keys and Computer link, never Audio.

**Who pairs.** The module pairs a device by itself and reports the link after the fact. So the core decides:

| Linked device | Gets |
|---|---|
| On the paired list | Its choices |
| The device the user asked for, linked within 2 minutes: the one Connect named, a PTT button after a button search or Connect, else one of the search's results. One device per search or Connect | Its kind's defaults; it goes on the paired list |
| Refused by the user | Nothing until the next search or restart. The link ends once, unless that would end another device's link too (the module ends every classic link at once) |
| Data link with no address | Nothing |
| Any other | Nothing, and the question **Bluetooth Pairing** comes up (screen `bluetooth-ask`); one device at a time |

Pair puts the device on the list with its kind's defaults. Don't pair or Back refuses it. A device that leaves before
the answer ends the question. The core goes through the linked devices again only when the links change (a new
link, one that ends, a data link's kind learned from the payloads), after an answer, a search, a Connect or a
Forget: the paired list is read from the codeplug area then, not every second.

**Name.** A module that still has the name it came with is given the codeplug's radio name once it is set up, or
"RadioFoundry" without one. The user can change the name and the 4- or 6-digit pairing PIN in the menu; each is read
back from the module after it is set.

## 4. Pairing and requests

| Request | Command |
|---|---|
| Search (Pair a device) | Every classic link ends, then a classic scan; found devices come in until the scan ends |
| Pair a PTT button | A Low Energy scan: the module links the first PTT button it finds |
| Connect | Link the address |
| Disconnect, Disconnect all | End the link, or every classic link and the PTT button's. The module has no command that ends one classic link: a device's Disconnect is Disconnect all while another classic device is linked (`bt_ends_alone`) |
| Forget | Off the paired list and allowed nothing at once; the link ends only when no other device shares its side (classic or Low Energy). Like a refused device, it gets nothing while it stays linked, until the next search or restart |
| Forget all devices | Every paired list entry removed and every link ended, after a question (screen `bluetooth-forget-all`, defaults to No) |
| Name, PIN | Set on both the classic and the Low Energy side, then read back |
| Levels | The headset's microphone and speaker gain, 5 steps mapped to the module's range |

Each request sets a bit; a request asked again before its command goes out is sent once.

## 5. Audio (`CONFIG_BT_AUDIO`)

The audio path follows the radio: transmitting from a headset's microphone opens the link and its microphone path,
receiving to a headset or headphones opens the link and its speaker path. Between the two the link stays open 5 s,
so a reply right after an over doesn't wait for the link. The board routes the radio's audio to the module and
back (`bt_port_t` route). **Radio speaker too** keeps the radio's own speaker playing with a headset linked.

A module that opens its audio link itself (`audio_by_module`) is asked for it the same way, and the route follows the
linked devices instead of the link: the speaker while one has a speaker, the device's microphone while transmitting
only if one has a microphone (headphones leave the radio's own microphone on). The route also says whether the link
is up.

## 6. Host link (`CONFIG_BT_HOSTLINK`)

A paired phone or computer allowed **Computer link** (section 3.1) gets the same host link as the USB cable (debug
link, CPS, KISS TNC, PPP) through the module's serial data link: an AT+ module's tunnel (section 2). Anyone paired gets every debug link command except STUB, BT's AT operation and DMRIP KEY, so the switch is off by default and
the menu's **Computer link** row starts off at every power-on. A board whose module's data link carries KISS frames
alone (`board_t.bt_host_keep`: the +IM_ module, section 2.3, where no other byte reaches the host link) keeps the
switch across power-on instead, in `settings_t.bt_host`.

The host link serves one port at a time. A request from the other port takes over only when no protocol holds the
current one (a hotspot, CPS, TNC or PPP session, or a frame under way); otherwise its bytes are dropped and counted.
Replies and output nobody asked for (the KISS TNC's received frames) go to the port of the last request. When the
Bluetooth link ends, the session on it ends too (PPP at once, with nothing sent) and the USB cable is the port again.

| Buffer | Size | Why |
|---|---|---|
| In ring | 256 B | What the peer sent until the host link task reads it |
| Out chunk | 224 B | One send. The writer fills it; the key scan sends the command set's header, the chunk and its trailer straight from it |

The writer waits while a chunk is out. An AT+ module answers each send OK or ERR within 300 ms; ERR drops the chunk
and the link. A module that doesn't answer a send frees the chunk once it is sent. A chunk the link can't carry
(`BT_DATA_NONE`) is dropped and counted refused, and the writer drops the rest of its write. A writer that waits 2 s
gives up on the rest. Over an AT+ module the reply goes in the tunnel the last payload came in (section 2). Over a Low Energy link at the default 20-byte payload per packet the link carries about 1.6 KB/s.

**Low Energy limits.** Measured on a module that bridges a Low Energy serial service:

| Limit | Effect | What the radio and the host do |
|---|---|---|
| A single write longer than 99 bytes | The module passes on only part of the write, so a `+DATA` length never completes | The parser drops a payload that gets no byte for 100 ms (`BT_STALL_MS`) and reads lines again. The host link's framing drops the cut request |
| Writes without response, 4 or more packets in a burst at the default 23-byte MTU | Data is lost | A host uses acknowledged writes of 96 bytes or less |
| Throughput at the default MTU | About 1.6 KB/s toward the host | A full debug link view takes about 15 s |
| Back-to-back acknowledged writes | The module acknowledges a write before it passes the write on, so the next write is lost | A host waits 40 ms after each write: about 0.76 KB/s toward the radio |

With these limits kept, debug link version replies, 512-byte memory reads, full views and pings all came back
complete.

**Serial bridge** (`serial_only`, section 2). The bridge sends what it holds once its UART goes quiet for about one
connection interval, and keeps only the last 120 or so bytes of a longer burst. The board writes one 20-byte packet,
then waits until 80 ms have passed (60 ms works at a 30 ms connection interval): about 250 B/s toward the host, a
full debug link view in about 50 s. Bytes that arrive while Computer link is off are read and dropped. The bridge
reports no links, so the page shows nothing connected.

## 7. Menu

Settings > Connections > Bluetooth:

| Row | Does |
|---|---|
| Bluetooth | On or Off. Off ignores the module; the module stays powered |
| Pair a device | Searches; the list shows each device found. OK connects |
| Pair a PTT button | Asks the user to press the PTT button |
| Paired devices | The paired list. A device opens Connect or Disconnect, Auto connect, its choices (Audio with `CONFIG_BT_AUDIO`, PTT and keys, Computer link with `CONFIG_BT_HOSTLINK`), and Forget |
| Disconnect all | Ends every link |
| Radio name | The name other devices see |
| Pairing PIN | 4 or 6 digits |
| PTT button press | Hold, or Toggles |
| Headset mic level, Headset volume | 5 steps (`CONFIG_BT_AUDIO`) |
| Radio speaker too | On or Off (`CONFIG_BT_AUDIO`) |
| Computer link | On or Off (`CONFIG_BT_HOSTLINK`) |
| Module version | The module's version as it reported it (`hal_bt_status_t.module`), "-" before it answered |
| Module update | Opens the update mode's page (7.1). Needs Bluetooth on, not a running module |

Screens: `bluetooth`, `bluetooth-found`, `bluetooth-paired`, `bluetooth-device`, `bluetooth-ask` (section 3.1),
`bluetooth-update` (7.1). The rows that need a running module
are dimmed until one is on, with the reason in a toast. A row for something the module can't do (`hal_bt_t.lacks`,
`HAL_BT_CAP_*`: a Low Energy PTT button, the name, the PIN, the levels, a serial data link) is dimmed with "Not on
this radio", and so is a device's Computer link without a serial data link. With a serial bridge (`serial_only`) every row but
Bluetooth and Computer link is dimmed. Pair a device says "Connect from the phone or computer", since the other device
starts the link; the others say "Not on this radio". Settings are stored in `settings_t.bt_off` and `bt_flags`
([settings-store.md](settings-store.md)).

### 7.1 Module update mode (`HAL_BT_CAP_HOLD`)

A module's maker may update its firmware over Bluetooth from a phone app; the radio has only to keep the module powered
and leave it alone. While the Module update page is open, `bt_set_hold(true)` sets `hal_bt_config_t.hold`, and the
device layer (`drivers/bluetooth/bt_dev.c`):

| While held | |
|---|---|
| Supply | On, whether or not the module answers: no restart, no `BT_S_ABSENT`. Also from "No module found": an interrupted update leaves a module that doesn't answer |
| Sent | Nothing: no session command, request, audio link, name, KISS pass-through or data |
| Received | Lines are still read (a `+IM_READY` or version changes nothing) |
| Links | Dropped from the radio's lists; the audio route goes back to the radio's speaker and microphone; scans and connects are refused |
| State | `HAL_BT_HOLD` (`BT_S_HOLD`) |
| Auto power off | Held while the page is open (`ui_app.c` use_tick) |

Leaving the page clears the hold: the supply goes off for `BT_IM_CUT_MS`, then the module starts as at power-on and its
version is read again. The mode is never stored. A command set that can't be held (the AT+ set) lists
`HAL_BT_CAP_HOLD` in `lacks`, and the row is dimmed. The page shows the module's version ("No answer" before it
answers) and the battery, with a warning below 50 %. PTT and APRS beacons are not blocked.

Tests: `btDevHoldTest` (15 minutes held with a silent module: the supply never drops and nothing goes out; held from
"No module found"; the restart and version read on leaving), `uiFlowTest` (the page, the version row, Back).

## 8. BT01 speaker microphone (`CONFIG_BT01`)

A speaker microphone's protocol plugs in behind `drivers/bluetooth/bt_spkmic.h`: binary payloads in, the next payload
due out, PTT and a key, and the screen view the core gives through `hal_bt_t.mic_view`, `mic_setting` and `mic_zone`.
`bt_dev.c` keeps the module, the lock and the raw log; the command set gives the send header (`data_head`). A new
protocol adds its switch to `BT_SPKMIC` and its own `bt_spkmic_<name>.c`; the core, the command sets and the boards don't
change. The BT01 is the one written so far, and works over either command set.

`drivers/accessory/bt01.h`: one session for two transports, the microphone cable and a module's data link.
Frame: `+ADATA:00,NNN` CR LF, NNN payload bytes, CR LF, 115200 8N1 on the cable. Over an AT+ module the radio sends
`AT+ADATA=01,NNN` CR LF and the payload. The payload's first byte is its id. The radio's payloads end in an 8-bit sum
of the bytes before it, counted in NNN; the microphone's have none.

| Id | From | Payload | Radio answers |
|---|---|---|---|
| 0x01 | Microphone | `01` and 15 text bytes, a model name and " COM MODE": opens the link | `03 01 00 00` + sum |
| 0x56 | Microphone | `56 b1 b2 b3 b4` + 18 bytes. b1 PTT level (nonzero held), b2 key code in the radio's key numbering, b3 key state (1 pressed, 2 held, 0 released) | `03 56 <1 PTT taken, else 0> 00` + sum |
| 0x61 | Microphone | Keep-alive | `03 61 00 00` + sum |
| 0x03 | Either | Acknowledgment of the other side's payload | nothing |
| other | Microphone | Settings, actions, screen state | `03 <id> 00 00` + sum, no effect yet |
| 0x62 | Radio | `62` + sum: the link ended | |

Each frame restarts a 4.5 s timer. When it runs out, PTT and the key are let go, so a microphone that goes away
mid-transmission doesn't hold the transmitter on. The session stays, because the microphone is silent while idle: the
radio's pushes (a call, a channel change) still go to it. The session ends when the module goes off or no device is
linked any more. Only the first 6 payload bytes are read; longer frames
(up to 157 bytes) are counted past. RAM: 16 B for the session, 10 B more for a cable's frame assembler.

Over Bluetooth the BT01 also sends text payloads, `+PTT=P`, `+PTT=R` and `+KEY=`, which the parser reads as for any
speaker microphone. The cable transport (`bt01_cable_byte`) is written and tested on the host but not yet connected
to a board's microphone UART.

## 9. RAM

Fixed sizes, no per-feature rings:

| Item | Bytes | Why this size |
|---|---|---|
| Parser line | 64 | Every field parsed sits in the first 64 bytes of a line |
| Scan list | 4 × 29 | A screen's rows; a full list keeps the strongest |
| Linked list | 2 × 29 | A PTT button and one other device; a data link has no entry |
| Request line | 48 | The longest command, the name set |
| Host link | 256 + 224 | Section 6 (`CONFIG_BT_HOSTLINK` only) |
| Raw log | 8 × 48 | Bring-up only (`CONFIG_BT_HOSTLINK`) |
| BT01 session | 16 | Section 8 |
| Session | 20 | The state, step and timers every command set shares |
| AT+ command set | 20 + 12 | Its tunnel, APRS and module state; the request queue |

One command set is built per board, so only its row counts.

The paired list lives in the codeplug; the menu shares one 48-byte text buffer between its screens.
