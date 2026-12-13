# Klimadan Nordic Modbus Bridge

An RS485 bridge for the **Klimadan Nordic 10C** ground-source heat pump. A small board
sits on the ribbon cable between the heat pump's TFT display and its bottom board. Its
ESP32 listens to the link, forwards the display's traffic and adds its own requests
(read values, write settings), so Home Assistant can monitor and control the heat pump
while the original display keeps working. The same board drives the heat pump's Smart
Grid inputs (SG1/SG2) through dry contacts.

> [!NOTE]
> **This project is mostly vibe coded.** The PCB generators, the firmware, the Home
> Assistant integration and most of these docs were written with AI coding agents,
> steered, reviewed and tested by one owner on one heat pump. It runs on that heat pump
> every day, but treat it as a hobby project: read the code before you trust it with
> yours.

> [!WARNING]
> Not affiliated with or endorsed by Klimadan. The bridge sits on the heat pump's
> internal bus and can change its settings; use it at your own risk. It never flashes
> or modifies the display or the heat pump's own boards, and it never writes to the
> compressor/expansion-valve (SEC) bus.

<p align="center">
  <img src="docs/images/pcb/angle.png" alt="Bridge PCB, 3D render" width="49%">
  <img src="hardware/case/images/case-assembled.png" alt="Case, assembled" width="49%">
</p>

## Contents

| Path | Contents |
|---|---|
| `hardware/bridge/` | KiCad 10 project of the bridge PCB, its generators (`tools/`) and design notes (`DESIGN.md`) |
| `hardware/case/` | 3D-printable case for the bridge PCB (`case.py`; STL/STEP built by CI) |
| `firmware/` | ESP32 firmware (`firmware/README.md`, HTTP API in `firmware/API.md`), for the bridge PCB and, in bypass only, a LilyGO T-CAN485 |
| `firmware/flasher/` | Browser flasher page (GitHub Pages; flashes the ESP32 over USB) |
| `custom_components/klimadan_nordic_modbus_bridge/` | Home Assistant integration, installable with HACS |
| `docs/bringup.md` | Step-by-step bring-up and test checklist |
| `docs/cards.md`, `docs/dashboard.md` | Dashboard cards and example dashboards |

The bus protocol (TFT ⇄ bottom board, and bottom board ⇄ SEC board) is documented in
the separate `klimadan-firmware` repository (`docs/rs485_protocol.md`,
`docs/analysis/sec_modbus.md`); the firmware here follows it.

## Status

* **Firmware:** host-tested against a bus simulator (listen, bypass, bridge, jobs) and
  running on the heat pump since November 2026, first on a LilyGO T-CAN485 in bypass.
  Reads and writes work.
* **Bridge PCB v0.3:** surface mount, 99 × 85 mm, ERC/DRC clean, BOM with Mouser part
  numbers. The cable supply is 12 V, so v0.3 has 12 V relays (v0.2 boards had 24 V
  relays that must be replaced, see `docs/bringup.md`). **Not ready to order** until the
  spare current on the cable's supply is measured (open item O2 in
  `hardware/bridge/DESIGN.md`).
* **Home Assistant integration:** in daily use.

## Hardware

### Bridge PCB

Two latched IDC headers (J1 to the display, J2 to the bottom board), two RS485
transceivers, relays that either pass the bus straight through (bypass) or put the
ESP32 in the middle (bridge), a 12 V → 3.3 V supply from the cable, an ESP32-DevKitC
socket, and two dry contacts (J3/J4) for the heat pump's SG1/SG2 inputs. Without
power, or in bypass, the display and the bottom board are wired straight together.

| Top | Angled |
|---|---|
| ![PCB top](docs/images/pcb/top.png) | ![PCB angled](docs/images/pcb/angle.png) |

All KiCad work runs in the official `kicad/kicad:10.0` Docker image, so no local KiCad
install is needed: `cd hardware/bridge; make sch erc board fab`. `make images` there
redraws the renders above.

### Case

A two-part 3D-printable case generated from the PCB layout, so a PCB change moves its
posts and cutouts with it. Print settings and screws: `hardware/case/README.md`.

| Assembled | Open, with the PCB |
|---|---|
| ![Case assembled](hardware/case/images/case-assembled.png) | ![Case open](hardware/case/images/case-open.png) |
| **Exploded** | **Lid underside** |
| ![Case exploded](hardware/case/images/case-exploded.png) | ![Lid underside](hardware/case/images/case-lid-underside.png) |

## Firmware and the bridge's web page

After a green CI run on the default branch, a browser flasher is published at the
project's GitHub Pages URL (`firmware/flasher/README.md`): connect the DevKitC by USB in
Chrome or Edge and flash the latest build without installing anything. Erasing wipes the
bridge's own settings (Wi-Fi is set up again); the heat pump display is never touched.
Once running, the bridge updates itself from its own page (*System → Firmware update*):
upload the release `.bin`, it goes to the spare OTA slot and the bridge restarts into it
(bypass mode only).

On first start the bridge opens a setup Wi-Fi network; join it and enter your Wi-Fi.
After that its page is at `http://klimadan-nordic-10c.local/`: live values, the
display's settings, the week calendars, alarms, a raw bus log and the system page.

| Overview | Heating |
|---|---|
| ![Web page: overview](docs/images/web/overview.png) | ![Web page: heating](docs/images/web/heating.png) |
| **Calendar** | **System** |
| ![Web page: calendar](docs/images/web/calendar.png) | ![Web page: system](docs/images/web/system.png) |

## Home Assistant integration

`custom_components/klimadan_nordic_modbus_bridge/` is a custom integration for the
bridge. It watches the heat pump, changes settings through the bridge's quiet-window
writes and resets alarms, while the display stays attached and in charge the whole time.

The repository root is a HACS repository (`hacs.json` + `custom_components/`):
**HACS → Custom repositories → this repository's URL, type Integration**. The separate
MQTT integration (`segadora/klimadan_homeassistant`, domain `klimadan`) is unaffected
and can run alongside it.

### Setting up

1. Put the bridge on your Wi-Fi (its setup Wi-Fi network, once) and install the
   integration (HACS, or copy `custom_components/klimadan_nordic_modbus_bridge`), then restart.
2. Home Assistant finds the bridge by itself: it announces `_klimadan-n10c._tcp` over mDNS
   (zeroconf). *Settings → Devices & services* shows it under *Discovered*; add it and
   choose a name and the language for alarm texts (DK/EN/DE).
3. Without discovery (another network, mDNS blocked): *Add integration → Klimadan
   Nordic Modbus Bridge* and enter its address, `klimadan-nordic-10c.local` or the IP.
4. If a password is set on the bridge (its page, *System → Password*), enter it in
   the same form. Readings work without it; every change (settings, switches,
   calendars, alarm resets) sends it. When the password is changed or added later,
   the next change fails and Home Assistant asks for the new password
   (*Settings → Devices & services*, "Reconfigure / re-authenticate").

The bridge is known by its MAC address. When it gets another IP address, discovery
moves the entry there by itself, so a fixed DHCP lease is not needed. mDNS does not
cross routers unless the router forwards it; Home Assistant should be on the bridge's
network.

### What you get

* Temperature sensors (frem/retur, system, VV (the heat pump's own value), VV top/bund, ude, brine,
  sugerør/væske/trykrør, ønsket fremløb), COP/SCOP, behov, varmeeffekt, tryk 1/2.
* One entity per underlying bus state: Status, Bro (bypass/bridge), opetid.
* *3-vejs ventil* (binary sensor): the board's reversing valve, `output_mask` bit 4 —
  off = central-heating position, on = hot-water position (it also moves during the
  board's motionering exercise). Identified from raw bus frames on 2026-12-09; unknown
  whenever the mask is missing or stale, never a stale on/off.
* *Varmeproduktion* (binary sensor): the heat-production relay, `output_mask` bit 1 —
  on while the compressor is enabled, in both central heating and hot water.
* *Udgange (rå)* (diagnostic): the board's relay/output bit mask as received, with the
  set bits as an attribute, for anything not named above.
* Aktuelle alarmer (binary sensor + sensor with names), alarm historical log.
* Numbers for the settings the display shows: brugsvand start/slut, varmestop,
  fremløb max/0C/min, curve shifts, SG-temperatures.
* Switches: brugsvand, centralvarme, Smart grid styring, elpatron at boost,
  Benyt kalenderindstillinger (the week calendars act only while it is on), and
  SG1/SG2 (dry contacts on the bridge board).
* *Bromode* (switch): the bridge's place on the bus — off = bypass (listen only),
  on = bridge (second master, relays closed, the `G` 18 read-outs are polled).
  The firmware makes both switches safe: relays close in a quiet window, and a
  switch back to bypass waits out the `G` 18 quiet time before opening. The
  *Bro* sensor shows the current mode; the switch is unavailable on the LilyGO
  build, whose firmware refuses bridge mode.
* Select: pump mode (OFF / Automatisk / Nødvarme / Manuel).
* Select: *Smart grid tilstand* sets SG1/SG2 together: Normal (off/off), Boost (on/on),
  EVU (on/off), Comfort (off/on). The SG1/SG2 switches follow it.
* Buttons: Opdater (re-read all settings from the board), hent/slet alarmhistorik,
  nulstil alarmer (all), Læs kalendere (re-read the week calendars).
* Week calendars: three sensors, *Kalender blokering* (1, the heat pump is blocked),
  *Kalender stop brugsvand* (2, no hot water) and *Kalender sænkning* (3, lowered
  heating curve). The state is today's marked hours (`00-03, 20-23`, or `ingen`),
  by Home Assistant's clock; the attributes hold every weekday and the raw masks.
* Long-term statistics (`state_class: measurement`) for every reading, so history
  outlives the recorder's ~10 days.
* Energy counters (kWh, kept over restarts): *Varmeenergi* in total, for centralvarme
  and for brugsvand, summed from the board's varmeeffekt; and *Elforbrug (estimeret)*
  the same three ways, as heat ÷ COP. No meter: the electricity figures are an
  estimate, and heat reported without a COP is left out of them. They fit the Energy
  dashboard (*Individual devices*).
  The hot water tank also heats while the pump heats the house: when the supply is
  well above the tank, the heating loop warms it (bus data 2026-12-09..11: the tank
  bottom gained about 2 °C per 10 minutes with the supply 10 °C or more above it, with
  the 3-way valve on the heating side). That heat is hot water, so it is moved from
  the centralvarme counters to the brugsvand ones; the totals do not change. Judged
  every 10 minutes of uninterrupted varme from the tank temperatures and the tank's
  volume (*Configure*, default 165 L, 0 = off); it only counts what the tank really
  gained, so it is a lower bound, about 1 kWh of heat (0.3 kWh of electricity) a day
  on the days measured.
* *Eleffekt* (W): the heat pump's current electricity use. With a power meter picked
  under the integration's *Configure* it is that meter's reading, negative or
  positive alike (the sign is ignored), and it follows the meter even while the
  bridge is away; without one it is *Eleffekt (estimeret)*, heat ÷ COP.
* Optional running cost: under the integration's *Configure*, pick an entity with the
  current electricity price (e.g. Nord Pool or Energi Data Service; one that includes
  tariffs and taxes for the full cost). In Home Assistant's currency per kWh (`/MWh`
  and `/Wh` are converted). That adds *Elomkostning i dag / denne måned / i år*: the
  electricity of each 10 s interval times the price at its start, starting again at
  midnight, the 1st and 1 January (local time) and kept over restarts within the
  period. The electricity is a power meter on the heat pump if you also pick one
  there (a power sensor in W or kW, negative or positive alike, as the size of the
  reading counts; the cost then runs without the bridge), else the
  estimate heat ÷ COP (the names then end in *(estimeret)*). Intervals without a
  valid power or price count nothing. Clear the price to remove the sensors.
* Dashboard cards, served by the integration itself (pictures below; options and
  details in [`docs/cards.md`](docs/cards.md)).

### Dashboard cards

Drawn with demo data, in Danish and the dark theme (the cards follow your Home
Assistant's language and theme). The graph and electricity cards read the recorder, so
their data is a made-up day. Options for each card: [`docs/cards.md`](docs/cards.md).

| Diagram | Central heating |
|---|---|
| ![Diagram](docs/images/cards/diagram.png) | ![Central heating](docs/images/cards/heating.png) |
| **Hot water** | **Week calendars** |
| ![Hot water](docs/images/cards/hotwater.png) | ![Week calendars](docs/images/cards/calendar.png) |
| **Graph** | **Electricity** |
| ![Graph](docs/images/cards/graph.png) | ![Electricity](docs/images/cards/usage.png) |
| **Alarms** | |
| ![Alarms](docs/images/cards/alarm.png) | |

### Week calendars

Write one day with the action `klimadan_nordic_modbus_bridge.set_calendar_day`:

```yaml
action: klimadan_nordic_modbus_bridge.set_calendar_day
data:
  calendar: 2          # 1 block heat pump, 2 stop hot water, 3 lower the curve
  day: monday          # monday ... sunday
  hours: "0-5, 22-23"  # inclusive ranges; "" = no hours, "all" = the whole day
```

The hours given replace the whole day. The bridge writes the day (`D 65`) and reads
it back (`D 64`); the action fails if the heat pump then holds something else. The
display shows the same calendars (its calendar screen) and can change them too.

### How writes work

Every number/switch/select change is a job: the bridge validates it against the
board's min/max, sends `D 02` in the next quiet window after the display's ACK
(never inside the boot bulk read), and the integration waits for the job result
(`/api/jobs`) before it shows the change. The display can refuse a change for
~2 min after one of its alarms (`refused`) — the integration surfaces that error.
It never shows an unconfirmed value as applied.


## Development

* `python3 -m unittest discover -s tests` runs the integration's pure-Python tests;
  `make -C firmware test` the firmware's host tests (ASan/UBSan, simulator).
* CI runs on GitHub Actions (`.github/workflows/ci.yml`): ERC/DRC, fab outputs, the
  case, the Python and firmware tests, the ESP-IDF builds (bridge PCB, LilyGO) and the
  flasher page. `validate.yml` runs `hassfest` and the HACS check.
* Every build output is a workflow artifact; the flasher is deployed to GitHub Pages
  from the default branch (once: *Settings → Pages → Source: GitHub Actions*).
* `.github/workflows/validate.yml` runs `hassfest` and the HACS check.
* **Releases** are made by [release-please](https://github.com/googleapis/release-please)
  (`release-please-config.json`, `.release-please-manifest.json`). Write commit messages
  as [Conventional Commits](https://www.conventionalcommits.org/): `fix: …` gives a
  patch release, `feat: …` a minor one, `feat!: …` or a `BREAKING CHANGE:` footer a
  major one; other types (`docs:`, `ci:`, `chore:` …) and plain messages make no
  release. On every push to the default branch release-please keeps one release PR
  open with the next version, `CHANGELOG.md`, `version.txt` and the `version` in
  `custom_components/klimadan_nordic_modbus_bridge/manifest.json`. Merging it creates the
  tag `vX.Y.Z` and the GitHub release, and the `release-assets` job attaches the
  firmware zips (PCB, LilyGO), Gerbers, BOMs, CPL, schematic PDF and case.
  A `Release-As: 1.0.0` footer in a commit forces a version. HACS offers the releases
  as the integration's versions.
  Once: *Settings → Actions → General → Allow GitHub Actions to create and approve pull
  requests*.

## License

Free for non-commercial use; commercial use needs the author's permission.

* **Software** (`firmware/`, `custom_components/`, `tests/`, CI):
  [PolyForm Noncommercial 1.0.0](LICENSE).
* **Hardware design** (`hardware/`: PCB, case and their generators) and
  **documentation** (`docs/`, this README):
  [CC BY-NC-SA 4.0](hardware/LICENSE): credit the author, no commercial use, and
  share changed versions under the same license.

These are not OSI open-source licenses, so the integration is installed as a HACS
custom repository rather than from the HACS default list.
