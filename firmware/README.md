# Bridge firmware (Klimadan Nordic 10C)

ESP32 firmware of the RS485 bridge for the Klimadan Nordic 10C heat pump: listens on the display bus, shows the heat pump on
a web page, and writes settings / resets alarms through the bus's quiet windows, all
while the Klimadan display keeps working as master. The API is
[API.md](API.md); the wire protocol is klimadan-firmware's
`docs/rs485_protocol.md` (wire-confirmed 2026-11-09).

## Layout

| Path | Contents |
|---|---|
| `core/` | Hardware-independent C11: frame layer (`kl_frame`), decoded model (`kl_model`), the bus engine with modes/jobs/quiet-window injector (`kl_bus`), JSON writer (`kl_json`), bus-log ring (`kl_logring`), tiny JSON reader (`kl_jparse`). Tested on the host. |
| `main/` | ESP-IDF v5.4 glue: UARTs/relays (`board.c` for the PCB, `board_lilygo.c` for the LilyGO, see Boards), bus task + one-minute `G 18` read (`main`), Wi-Fi + setup AP (`wifi`), mDNS (`discovery`), HTTP server + WebSocket (`web`), firmware update (`ota`). |
| `test/` | Simulator of the whole bus (TFT round robin + bottom board + 2-wire bridge model) and the checks. |
| `web/` | The single-page UI (no CDN, no build step). |
| `data/` | `settings.csv` and `alarm_codes.csv`, generated name tables copied from the klimadan-firmware / kl_tft-firmware repos (regenerate only there). |

## Discovery

The bridge announces itself over mDNS: host `klimadan-nordic-10c.local` and the service
`_klimadan-n10c._tcp` on port 80, TXT `mac`, `board`, `fw`, `path`. Home Assistant's
integration matches the service type (`custom_components/klimadan_nordic_modbus_bridge/`). The mDNS component comes from
the ESP-IDF component registry (`main/idf_component.yml`, pinned `espressif/mdns`
1.14.1; `dependencies.lock` holds the resolved hash). The build downloads it once into
`managed_components/` (not committed).

## Boards

One firmware, two boards. CMake's `KL_BOARD` picks the pin layer; everything else
(bus engine, web page, API) is the same code.

| `KL_BOARD` | Board | RS485 | Modes | SG relays | CI job, artifact |
|---|---|---|---|---|---|
| `pcb` (default) | bridge PCB v0.2 or v0.3 (same pin map) with the ESP32-DevKitC | U1 (display side) + U2 (board side) | bypass and bridge | yes | `fw-build`: `*.bin` at the artifact root (also on the Pages flasher) |
| `lilygo` | LilyGO T-CAN485 (ESP32 + MAX13487E) | one port, in parallel on the display bus | bypass only | none | `fw-build-lilygo`: `lilygo/*.bin` |

On the LilyGO, `/api/mode` refuses `bridge` and `/api/relay` refuses everything, both
with `err` `board`. The MAX13487E has no driver-enable pin, so `board_lilygo.c` keeps
DI (GPIO22) a high GPIO and connects the UART's TX to it only while a frame is sent,
and returns it to a high GPIO right after. `/RE` (GPIO17) is high, so the chip's
AutoDirection switches the receiver off while it drives and our own frames are not
echoed (confirmed on the heat pump on 2026-11-13: none of 13 sent frames came back).

### LilyGO wiring

**Power the LilyGO from USB-C only.** Its supply input takes 5–12 V. Do not connect it
to the cable's supply (12 V, the top of that range).

Heat pump **off at the mains**. Wire the LilyGO in parallel on the display bus: A to
cable pin 5 (or 6), B to cable pin 7 (or 8), GND to pin 9 (pin map measured by the
owner, 2026-11-10, `hardware/bridge/DESIGN.md` §2). Power the LilyGO by USB and let it
boot **before** switching the heat pump on.

A/B must not be swapped (`rs485_protocol.md` §6). If they are, every byte counts as junk
and no frame decodes, although bytes still arrive in the bus rhythm (about 8 bytes, then
about 16 bytes 10–40 ms later, every 120 ms); the TFT's `42` reads as `af`, so most data
contains `af ed ff`. Software cannot fix this: the MAX13487E only drives while DI is low,
so our frames would go out with the wrong polarity. Switch off and swap the wires.

Not settled: **termination on the LilyGO.** Measure A–B on the unpowered board. About
120 Ω means it has a termination resistor, a third 120 Ω load on a bus that is already
terminated. Record the value before wiring it in; whether to remove it is the owner's
call.

### First run on the heat pump (2026-11-13/14)

Measured with the bus engine (`core/kl_bus.c`) on the LilyGO, at 115200, in bypass:

* 11 `D 01` reads and one `D 02` write of setting 67 (Brugsvand start temperatur,
  30 → 31, limits 25–55). The bottom board echoed `54 44 06 02 43 1f 19 37 01` (value 31,
  min 25, max 55, type 1), and later reads returned 31. The TFT kept polling without a
  break; over about 6700 frames there were 0 collisions and 0 bad CRCs.
* **The bottom board answers our frames slowly:** after 38–45 ms (7 replies timed),
  against a median of 11 ms (max 21) for the TFT's. We send 2 ms after the TFT's ACK. With
  `KL_REPLY_US` at 40 ms the write's echo counted as a timeout and was sent again. Fixed:
  `KL_REPLY_US` is 80 ms, still before the TFT's next request about 110 ms after the ACK.
  The simulator's board answers our frames after 45 ms, and a read of all 110 settings
  must finish without a retry (that test fails with 40 ms).
* **Only the first frame after boot went out.** The UART driver had a 512-byte TX ring
  buffer, so `uart_wait_tx_done()` could return before the ISR had moved the bytes into
  the FIFO, and releasing TX cut the frame off. Fixed: no TX ring buffer, the frame goes
  straight into the FIFO.
* **`G 18` read-outs (2026-11-14).** The board answers our `G 18 r` after 56–96 ms, or not
  at all in streaks of up to three requests (~360 ms). Sometimes it answers ~120 ms late,
  after the display's next request, and that late reply corrupted the display's ACK: 4 bad
  frames in 40 s, `42 01 01 38 45 de` arriving as `…55 de`, `…65 de`, `…75 dd`, each in
  the cycle after an unanswered `G 18`. On the shared BYPASS wire the bridge therefore
  never sends `G 18` itself (`core/kl_bus.c` finishes such a job without transmitting;
  `G18_POLL_BRIDGE` in `main/main.c` only submits it in BRIDGE mode); it only decodes the
  replies to the display's requests. In BRIDGE mode the relays split the bus, and the
  bridge reads all 19 read-outs itself, once a minute, one request per quiet window:
  replies to its own requests are held back from the display segment while the read is
  queued and for a quiet time after it (`KL_G18_QUIET_US`, core/kl_bus.c), so a late one
  cannot collide with the display's frames; the trade-off is that the display's own
  read-out pages may time out and retry while the read runs (about 5 s) — its normal
  recovery. Requests are at least 250 ms apart (`KL_G18_SPACING_US`): the board drops a
  request that arrives while it still works on the previous one, and its replies take up
  to ~200 ms (measured 2026-12-10), past the bridge's 150 ms deadline. Some timeouts on
  the web page are therefore normal; a late reply is still decoded. The engine also keeps the bypass relays open until that quiet time has
  passed after our last `G 18` request, so a mode switch cannot put a late reply on the
  shared wire. With the polling off in BYPASS: 0 bad CRCs and 0 collisions over several
  minutes.

## Build

* `make -C firmware test` — host tests (ASan/UBSan, `-Werror`); what CI runs.
* `docker run --rm -v "$PWD:/project" -w /project/firmware espressif/idf:v5.4.1 \
  bash -c "idf.py set-target esp32 && idf.py build"` — the ESP32 image for the PCB.
  Mount the repository root: the firmware version is read from
  `.release-please-manifest.json` there (the release version; `fw` in `/api/state`).
* The same with `idf.py -B build/lilygo -DKL_BOARD=lilygo set-target esp32` and
  `idf.py -B build/lilygo -DKL_BOARD=lilygo build`: the LilyGO image in
  `build/lilygo/`. Flash it over the LilyGO's USB-C with `esptool.py --chip esp32
  write_flash 0x1000 bootloader.bin 0x8000 partition-table.bin 0x370000
  ota_data_initial.bin 0x10000 klimadan-nordic-modbus-bridge.bin` (or run the same command
  in the `espressif/idf:v5.4.1` image with `--device /dev/ttyACM0`).

Every green `fw-build` run is picked up by the `pages-build` job, which publishes the
**browser flasher** (see `flasher/README.md`): open the project's GitHub Pages
URL in a desktop Chromium browser (Web Serial), plug the DevKitC in on USB,
Connect, pick the port, confirm the erase prompt on first install and wait for
Done. Same bins, addresses and erase NVS caveat apply as for a USB serial
`esptool` flash: 0x1000 bootloader, 0x8000 partition table, 0x370000 `otadata`,
0x10000 app (the flasher writes all four). None of them touches NVS (0x9000–0xefff), so a
flash without erase keeps the Wi-Fi settings and the password.

Flashing and bring-up are in `docs/bringup.md` — the ESP32 boots only the bridge, the
TFT and heat pump boards are untouched by a flash of this image.

## Firmware update (over the air)

The bridge can update itself from its own page, *System → Firmware update*: pick the
`klimadan-nordic-modbus-bridge.bin` from a release (or the flasher's `firmware.zip`) and
upload it. The image goes into the spare OTA slot, is checked, and only then selected for
the next boot; the bridge restarts into it about a second later and the page reloads with
the new version. A bad or interrupted upload leaves the running firmware in place, and an
image that does not boot is rolled back by the bootloader
(`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`; `main.c` confirms the image once the bridge is
up). Settings, Wi-Fi and the password are kept.

* **Bypass only.** Writing flash stalls the bus task for a moment; in bridge mode that
  would drop forwarded frames and break the display link. The page disables the button
  unless the bridge is in bypass, and `POST /api/ota` refuses otherwise (`err` `mode`).
* The two slots are `partitions.csv` (`ota_0`/`ota_1`, 0x1B0000 each). A USB flash is
  unchanged: the app still starts at 0x10000, the start of `ota_0`
  (`flasher/README.md`). Erasing (the flasher's "Erase device") clears `otadata`, so the
  bridge boots `ota_0` again — the same bin the flasher writes.
* The browser flasher and the `esptool` command above also write a fresh `otadata`
  (`ota_data_initial.bin`), so a USB flash boots `ota_0` again even after an
  over-the-air update. Flashing only the three other bins by hand after an OTA needs
  `erase_flash` first (or the `0x370000` line), or `otadata` keeps selecting the slot the
  update used.
* NVS keeps the earlier single-app layout's place and size (0x9000, 0x6000), so a USB
  flash from firmware without OTA keeps the Wi-Fi settings. Never move or shrink it:
  the first OTA layout cut it to 0x4000, NVS was not accepted and the firmware erased it
  (`partitions.csv`).
* The API (`POST /api/ota`) and its error values are in `API.md`.

## The bridge as the bus time source

The heat pump's time of day comes from the display's RTC, pushed to the bottom
board about every 2 s as an `X` frame (rs485_protocol.md §5 'X'); the board runs
its week calendars against that clock, so a wrong display clock silently shifts
the calendar hours. In bridge mode the bridge therefore rewrites the time bytes
of every forwarded `X` frame with its **own** SNTP-synced local time (and a fresh
CRC) before the frame reaches the board — the display stays master, nothing else
changes on the wire.

* Time comes from SNTP (`pool.ntp.org`, `KL_NTP_SERVER` in `main/wifi.c`), in the
  Europe/Copenhagen timezone with DST (`KL_TZ`), started when the bridge first
  gets an IP.
* Guards: bypass mode is untouched (the bridge never writes there); if SNTP has
  not synced, or the display's time is already within 30 s of ours, the frame is
  forwarded byte-identical. Held frames are never rewritten.
* The weekday uses the display's convention, Monday=0 (measured on the live bus).
* `/api/state`'s `bus` counters include `time_rewrites` — it grows only when the
  bridge actually replaces a drifted clock. The *Display clock* row on the web
  page still shows the display's own time, so drift stays diagnosable.
* To disable: set the time source to none (a one-line change in `main.c`) or
  build with the `kl_bus_set_time_source` call removed, and reflash.

## Bus safety rules (implemented in `core/kl_bus.c`, exercised by the simulator)
* Writes are enabled but only ever sent **one frame per quiet window**: the ~100 ms
  silence after each display ACK, never inside the display's start-up bulk read `s`,
  and only after a new display request has been seen since our last frame.
* Every setting write is checked against the `D 01` min/max at submit time and again
  right before it goes on the wire; 16-bit settings (type 0x15) are refused because
  their limits have not been documented.
* Bypass/bridge modes per the relays on the PCB: bypass = relays off, the bridge is a
  second master on the shared bus; bridge = segment separated, frames forwarded, our
  own replies withheld from the display.
* Fail-safe: 5 forwarded display requests without an answer in bridge mode → back to
  bypass at once.
