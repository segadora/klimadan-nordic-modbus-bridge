# Bridge firmware — HTTP / WebSocket API

The bridge serves its page from `<ip>/` and the REST + WebSocket API under
`/api/*` and `/ws`. Plain HTTP on port 80. Reads are open; the control endpoints can
be protected by a password (below, "Password"). Plain HTTP carries it unencrypted, so
it keeps people on the network from changing things by accident or casually, it does
not replace a trusted network.

Concurrency: every read is built with the bus task briefly paused, writes are queued as
jobs (below), so nothing here can ever stall the RS485 bus.

## Job flow (how control works)

Nothing on the bus is touched synchronously; a write is a **job**:

1. `POST /api/setting` (or another control endpoint) → `{"ok":true,"id":42}`.
   A validation problem is rejected here, with `"err"`:
   `arg` index/value out of range · `unknown` board limits not received yet ·
   `range` value outside the board's min/max · `u16` 16-bit setting (type 21),
   refused · `busy` job queue full.
2. The bus engine sends the frame **once per quiet window** — the ~100 ms silence that
   follows every display ACK (never inside the start-up bulk read `s`), so the display's
   own polling is never starved. Each job tries max 3 times.
3. `GET /api/jobs` (or the WS `jobs` push) reports a job back:
   `res`: `ok` · `refused` (`F 03 02`, within ~2 min of the alarm) ·
   `mismatch` (reply echoed another value, `value` = echo) · `timeout` ·
   `no_reply` (`F 04`, no reply defined) · `invalid` (limits changed since submit).

The display stays master at all times. If someone works while the display is mid-write
its poll wins; a bridge that misses 5 forwarded requests in a row drops to bypass.

## GET endpoints (all `Cache-Control: no-store`)

### `/api/state` — the live page state

```json
{"t":"state","uptime_s":123,"fw":"0.1.0","board":"pcb","mac":"b0:3f:d3:2c:cd:00",
 "relays":{"bridge":true,"sg1":false,"sg2":false},
 "wifi":{"ap":false,"rssi":-58},
 "bus":{"mode":"bridge","mode_pending":false,"queued":0,"last_rx_ms":3,
        "frames_tft":100,"frames_board":98,"bad_crc":0,"junk":0,"sent":5,
        "replies":5,"timeouts":0,"late":0,"collisions":0,"forwarded":99,"held":1,
        "failsafe":0},
 "status":{"code":3,"name":"varme"},
 "values":{ ... see scaling ... },
 "alarms":{"active":[21,55],"any":true,"words":[402653184,0,0]},
 "tft_time":"2026-11-10 14:20:05",
 "raw":{ ...undecoded words, for the detail view ...,
        "age_s":{"temp":1,"refrig":1, ..., "version":-1}}}
```

* `bus.timeouts` counts requests not answered within the deadline; `bus.late` how many
  of those were `G 18` requests whose reply arrived afterwards and was still used. The
  difference is what was really lost (the page shows the two separately).
* `values` from `B 01 02` (identified against the display's "Udlæsninger" pages,
  2026-11-13): `kompressor_hastighed` compressor speed in rpm ("Komp. hastighed");
  `varmepumpe_hastighed` / `koldpumpe_hastighed` heating and brine pump speed in %, as
  the display shows them (100 − v/4095, the PWM is inverted); `pwm_1` the fourth word,
  not identified, as a raw share of 4095 in %. `tryk_1` / `tryk_2` are the evaporating
  and condensing pressure ("Fordampningstryk", "Kondenseringstryk"), `brine_frem` /
  `brine_retur` are "Brine ind" / "Brine ud".
* `values` from `G 18` (the display's "Udlæsninger" pages 3/4, klimadan-firmware
  rs485_protocol.md §5 `G`): `exv_aabning` (%), `overhedning` and `komp_overhedning`
  (superheat, K), `fordampning_temp` and `kondensering_temp` (°C), `kompressor_stroem` and
  `inverter_stroem` (A), `inverter_ipm_temp` and `inverter_motor_temp` (°C), all with two
  decimals; the status codes `sec_status`, `hastighed_status`, `drev_status`,
  `drev_hast_status` (meaning unknown). In BRIDGE mode the bridge reads them itself
  once a minute (`G18_POLL_BRIDGE` in `main/main.c`): replies to its own requests are
  held back from the display segment while the read runs and for a quiet time after,
  so a late one cannot collide with the display's frames (see `firmware/README.md`).
  In BYPASS they come only while the display shows those pages, and the bridge never
  asks for them itself (the board's late `G` 18 reply corrupted the display's ACK on
  the shared wire, 2026-11-14), so they can be old: `raw.age_s.g18` gives their age,
  `raw.g18` the 19 raw words.
* `board`: `pcb` or `lilygo` (firmware/README.md, Boards). `mac`: the Wi-Fi station
  MAC, the bridge's stable id (Home Assistant keys its entry on it).
* `status.name`: `noConnection off standby varme brugsvand frost evuLock motionering
  manuel pcbTest` (klimaDan's names, `A 02` d1).
* `alarms.active` = indices 0…111 that are set (`null` until `F 01` answered at least
  once). Alarm **code = index + 1** in `data/alarm_codes.csv` (`code` column names
  map to the alarm codes; unit `unit_code` column is unused for alarms).
* `raw.age_s[group]` = seconds since that frame group was last seen; `-1` never.

### `/api/settings` — all 110 settings raw

```json
{"t":"settings",
 "settings":[ {"v":10,"min":0,"max":100,"type":21,"age_s":124} , null, ... ],
 "calendar":[0,0, ... 21 values ...]}
```

`null` = the board has not sent that index yet. `type` 21 (`0x15`) marks a 16-bit
setting that takes two slots and is refused for writes. Names come from
`/settings.csv` (index column ↔ the array index).

`calendar` = the three week calendars, 21 hour masks: index n = (calendar − 1) · 7 +
day, day 0 = Monday … 6 = Sunday, bit h = hour h (0…23). Calendar 1 blocks the heat
pump, 2 stops hot-water production, 3 lowers the heating curve (setting 37). They act
only while setting 35 "Benyt kalenderindstillinger" is 1. All zero until the board has
sent them (`/api/state` `raw.age_s.calendar` is `-1` until then).

### `/api/alarmlog`

```json
{"t":"alarmlog","fetching":false,"complete":false,
 "slots":[[2,55,14,20,11,10], null, ...10 entries...]}
```

slot = `[marker, code, hour, minute, day, month]` exactly as on the bus; `marker 0`
is the next slot to be overwritten (so newest first after fetch).

### `/api/jobs` — feed of finished jobs, newest first, up to 16 kept

```json
{"t":"jobs","jobs":[{"id":42,"type":"write","i":13,"v":55,"res":"ok",
                     "value":0,"ago_ms":1520}]}
```

### `/api/log` — stored bus frames

`?from=SEQ` (default 0 = the oldest still held; the ring holds 512 frames).
Chunked lines, one `logbatch` each (up to 24 frames per chunk). The response ends at
the newest frame stored when the request came in, so it always finishes; frames that
arrive meanwhile come over the WebSocket, or with the next request.

```json
{"t":"logbatch","next":512,"frames":[{"t":"frame","ms":158,"src":"tft","ok":1,
        "hex":"87a201380200a589"},{"t":"frame","ms":165,"src":"board",
        "ok":1,"hex":"87a2013801c589"}],"last":511}
```

* `ms` ms since boot (frame time), `src`: `tft | board | esp`, `ok` = CRC good.
* `hex` without separators, in wire order. `next` = the sequence number the next
  stored frame will get, `last` = the sequence number of this batch's last frame, so
  the next request is `?from=last+1`. A batch is never empty; a request with nothing
  to send answers with an empty body.

## WebSocket `/ws`

One push task streams server messages once per tick; the client decodes by `t`:

* 1 Hz `{"t":"state", ...}` — exactly `GET /api/state`. One full state is also
  sent right after the handshake.
* `{"t":"settings", ...}` / `{"t":"alarmlog", ...}` whenever the bus task
  refreshed one of those documents (`"complete":false` while a fetch runs).
* `{"t":"jobs", ...}` — the results since the last push (they are also re-sent
  if the connection re-opens).
* `{"t":"logbatch", ...}` — only after the client sends `{"log":true}`;
  `{"log":false}` stops it. The stream carries new frames only, back catalog
  comes from `/api/log`.

## POST endpoints (JSON body, JSON reply: `{"ok":true,"id":N}`) or
`{"ok":false,"err":"reason"}`)

| endpoint | body | job | notes |
|---|---|---|---|
| `/api/setting` | `{"i":13,"v":55}` | write | checked against `min`/`max` here and at send |
| `/api/relay` | `{"sg1":true}` or `{"sg2":false}` | — | SG dry contacts, at once. LilyGO build: `err` `board` (no relays) |
| `/api/mode` | `{"mode":"bridge"}` or `"bypass"` | — | relays move in the next quiet window. LilyGO build: `bridge` gives `err` `board` |
| `/api/alarms/reset` | `{"n":21}` | reset_alarm | `{"all":true}` queues one job per active alarm and answers `{"ok":true,"id":N}` with N = the number of jobs (not a job id); `err` `none` = no active alarm |
| `/api/alarmlog/fetch` | `{"clear":false}` | log | or `true` for `L 03` clear |
| `/api/refresh` | `{}` | read_all | re-reads all 110 settings, one per quiet window (~2 min) |
| `/api/calendar` | `{"cal":2,"day":0,"mask":15728655}` | cal_write | one day: `D 65 n mask`, then `D 64 n` reads it back; `ok`, or `mismatch` with `value` = what the board holds (−1: no data). `err`: `arg` (cal 1…3, day 0…6, mask < 2²⁴) |
| `/api/calendar/refresh` | `{}` | cal_read | re-reads all 21 calendar days (`D 64 0…20`, ~3 s) |
| `/api/wifi` | `{"ssid":"x","pass":"y"}` | — | NVS save, disconnects; the ESP restarts ~2 s after the save. If there is no answer the device re-creates the setup AP after 30–60 s. |
| `/api/ota` | the raw app image (`.bin`) as the body | — | firmware update, see below. `{"ok":true,"version":"0.2.0"}` and restarts ~1 s later; `err` `mode` (not in bypass), `busy`, `nopart`, `size` (does not fit / Content-Length mismatch), `write`, `invalid` (bad image), `wrong` (another project's app), `setboot` |

## Firmware update (`/api/ota`)

`POST` the app image (`klimadan-nordic-modbus-bridge.bin`) as the request body, with
`Content-Length` = the file size; the whole body is written into the spare OTA slot
(`partitions.csv`: `ota_0`/`ota_1`), checked (image magic and checksum), and only then
selected for the next boot. The reply is `{"ok":true,"version":"<new version>"}` and the
bridge restarts about a second later; a failed or interrupted upload leaves the running
firmware untouched. Settings, Wi-Fi and the password are kept (NVS is not touched).

* **Bypass only** (`err` `mode` otherwise). Writing flash stalls the bus task for a
  moment; in bridge mode that would drop forwarded frames and break the display link.
* An image that does not boot is rolled back by the bootloader
  (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`); `main.c` confirms the new image once the
  bridge is up. A USB flash (flasher) writes `ota_0` at 0x10000 plus a fresh `otadata`,
  so it boots `ota_0` again.
* One upload at a time (`err` `busy`). Plain HTTP: use the password (above) on networks
  you do not fully trust.

## Password

Off until set. When set, every POST endpoint (the table above, `/api/auth` and
`/api/password`) needs the header `X-Password: <password>`, percent-encoded
(`encodeURIComponent`, Python `urllib.parse.quote(pw, safe="")`). Missing or wrong:
HTTP **401** with `{"ok":false,"err":"auth"}` (no `WWW-Authenticate`, so browsers show
no login box of their own). After a wrong password every check is refused for one
second. GET endpoints and `/ws` stay open.

| endpoint | body | notes |
|---|---|---|
| `GET /api/auth` | — | `{"password":true}` if one is set |
| `POST /api/auth` | `{}` | checks the header only: `{"ok":true}` or 401 |
| `POST /api/password` | `{"new":"..."}` | sets or changes it (6…63 bytes; `err` `short`), `""` removes it. Needs the current password when one is set |

Stored in NVS (namespace `auth`) as a random 16-byte salt and SHA-256(salt ‖ password).
Forgotten: erase the flash (browser flasher, "Erase device"), which also clears the
Wi-Fi setup.

## Name tables

`/settings.csv` and `/alarm_codes.csv` (columns `index,code,name_DK,name_EN,name_DE,…`
and `code,kind,DK,EN,DE`), used by the page for labels. They are the generated name
tables from the sibling repo — rebuild only there.

## Base HTTP extras

* `GET /` — the static page (one file, no CDN). The name tables above are fetched
  by the page for its labels.
* mDNS: host `klimadan-nordic-10c.local`, service `_klimadan-n10c._tcp` (`README.md`, Discovery).
