# Dashboard examples

The integration serves its cards itself, so there is no resource to add: after a
restart the cards are in the card picker, and `custom:klimadan-n10c-…` works in YAML.

The graph card needs the recorder (statistics or history), which Home Assistant has
by default. Its switches and settings write through the integration's entities, so
each change is still the bridge's checked quiet-window job.

The graph card has a small visual editor: title, values preset, the controls under the
graph and the window. The electricity card's editor sets the title, period, days and
language; the diagram card's sets the title, the weather over the
garden (Open-Meteo), its coordinates, the Christmas decoration and the language. The
alarm card's editor sets the title and language; the calendar card's sets the title,
the calendar it opens with and the language; the language switches the card labels
and the alarm names. Custom series and custom control lists are edited in
YAML.

![Example dashboard with demo data](images/dashboard-example.png)

## The layout

Two sections (columns) in a sections view, four graph cards. The heating and hot water
presets put their switches and settings under the graph themselves; Brine and Væsker
have none. The explicit `title:` keeps the Danish names when Home Assistant runs in
English.

```yaml
title: Varmepumpe
views:
  - title: Varmepumpe
    type: sections
    max_columns: 2
    sections:
      - type: grid
        cards:
          - type: custom:klimadan-n10c-graph-card
            title: Centralvarme
            preset: heating
            hours: 6
          - type: custom:klimadan-n10c-graph-card
            title: Brine
            preset: brine
            hours: 6
      - type: grid
        cards:
          - type: custom:klimadan-n10c-graph-card
            title: Varmtvandsbeholder
            preset: hotwater
            hours: 6
          - type: custom:klimadan-n10c-graph-card
            title: Væsker
            preset: liquid
            hours: 6
```

On a narrow screen the two sections stack, so the order becomes Centralvarme, Brine,
Varmtvandsbeholder, Væsker.

## Graph card

A preset, a longer window:

```yaml
type: custom:klimadan-n10c-graph-card
title: Centralvarme
preset: heating
hours: 24
```

Your own series, with names and colours (the default order is orange, blue, red,
purple, green, grey):

```yaml
type: custom:klimadan-n10c-graph-card
title: Varmepumpe
hours: 12
series:
  - key: varme_frem
  - key: varme_retur
  - key: ude
    name: Ude
    color: "#3aa76d"
```

Series keys are the integration's translation keys: `varme_frem`, `varme_retur`,
`system_frem`, `vv`, `vv_top`, `vv_bund`, `ude`, `brine_frem`, `brine_retur`,
`sugeroer`, `vaeske`, `trykroer`, `oensket_fremloeb`, `behov`, `varmeeffekt`, `cop`,
`scop`, … (`entity.py`/`sensor.py`).

Any Home Assistant entity, also one from another integration:

```yaml
type: custom:klimadan-n10c-graph-card
title: Stue og ude
hours: 48
series:
  - entity: sensor.stue_temperatur
    name: Stue
  - entity: sensor.ude_temperatur
    name: Ude
    color: "#3aa76d"
```

Or override the entities a preset uses:

```yaml
type: custom:klimadan-n10c-graph-card
preset: heating
entities:
  varme_frem: sensor.my_supply
```

With more than one bridge, pin the card to one of them:

```yaml
type: custom:klimadan-n10c-graph-card
device: <device id>
preset: hotwater
```

## The controls under the graph

Without `controls`, a preset supplies them:

- `heating`: Centralvarme (switch), Ønsket fremløb (reading), Forskydning (number)
- `hotwater`: Brugsvand (switch), Start (number), Slut (number)
- `brine`, `liquid`, and custom `series`: none

No controls at all:

```yaml
type: custom:klimadan-n10c-graph-card
preset: heating
controls: []
```

Your own list — translation keys, entities, or objects with `title`, `icon`, `control`
(`switch`, `number` or `read`), `signed` and `color` (the icon chip's colour: `red`,
`blue`, `green`, `orange`, `primary` or any CSS colour):

```yaml
type: custom:klimadan-n10c-graph-card
preset: brine
hours: 6
controls:
  - key: setting_10
  - key: oensket_fremloeb
    color: red
  - key: setting_22
    title: Forskydning
  - entity: number.my_number
    title: Test
    icon: mdi:thermometer
    control: number
    signed: true
    color: "#2196f3"
```

The control is taken from the entity's domain when it is not given (`switch` and
`input_boolean` get the power pill, `number` and `input_number` get −/+). A switch is
one job on the bus per click; `+/−` collects clicks and writes once, 1.5 s after the
last one. `signed` shows a `+` on positive numbers (default for the curve shifts).

## Electricity card

```yaml
type: custom:klimadan-n10c-usage-card
period: range     # day | week | year | range
days: 14          # the range it opens with
language: da      # optional, default Home Assistant's language
```

Hover a bar for its period and value; the kWh / kr toggle switches the bars between
energy and cost. Each bar is split by the electricity the central heating and the hot
water used in that bar (*Elforbrug centralvarme* and *Elforbrug brugsvand*), so in the
cost view the two parts are their cost; the legend under the chart and the hover box
name the parts. The *Periode* tab shows the two date fields.

## Calendar card

```yaml
type: custom:klimadan-n10c-calendar-card
calendar: 2       # the one it opens with: 1 block, 2 stop hot water, 3 lower the curve
title: Ugekalendere   # optional
language: da      # optional, default Home Assistant's language
```

The three tabs switch between the heat pump's week calendars; the week starts Monday
and today's row is marked. Click or drag across the hours to mark and unmark them, then
*Gem*: every changed day is written once with the integration's `set_calendar_day`
action (one `D 65` and one read-back `D 64` per day, each in a quiet window), and the
card shows what the bridge read back. *Fortryd* drops the changes. *Læs kalendere*
reads all three calendars from the board again (21 quiet windows); the card does that
once by itself when it meets them unread.

The switch in the header is *Benyt kalenderindstillinger*: the heat pump follows the
calendars only while it is on, and the card says so when it is off. Turning it on asks
first, as the bridge's own page does.

## Notes

- The graph reads 5-minute statistics first and falls back to the recorder history
  for series without them. It refreshes about every 5 minutes; the big values on top
  are live.
- A hover (or a drag on a touch screen) shows the time and each series' value at that
  point.
- The legend, header and control rows show the entity name without the device prefix:
  *Varme frem*, not *Varmepumpe Varme frem*. An explicit `name:`/`title:` is kept as
  written.
- Every card takes `language: da` or `language: en`; without it the card follows Home
  Assistant's language. This also changes the number and date formatting.
- The electricity card shows the period and value of a bar under the pointer; the
  graph card does the same for each series.
- The controls only write through the integration's `switch`/`number` entities, so the
  bridge still validates the value against the bottom board's min/max and writes it in
  a quiet window after the display's ACK.
- The older combined cards (`klimadan-n10c-heating-card`, `-hotwater-card`, …) are
  unchanged and still work.
