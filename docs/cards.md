# Dashboard cards

The integration serves and registers these Lovelace cards itself: after installing it
and restarting Home Assistant they are in the card picker. Pictures are in the
[README](../README.md#dashboard-cards);
`dashboard.md` has complete example dashboards.

## The cards

* `custom:klimadan-n10c-card`: drawn like the display's *Diagram* page, with the hot
  water tank and the shower on the left, and the radiator and the brine loop in a bit
  of garden on the right; the figures (heat output, COP, SCOP, demand) sit in tiles
  above it, and outdoor and the desired supply are printed in the drawing. The tank
  and the radiator are shaded top-to-bottom: the tank's red end is the hot-water stop
  temperature, and the radiator is red from the desired supply down to blue 10 °C
  below it. The pipes of the active circuit and the brine loop flow while the heat
  pump makes central heating or hot water. The tank has a dial whose needle shows
  the hot water temperature, and beside it someone showers under that temperature,
  with steam rising while the heat pump makes hot water; with `shower_light:
  light.bathroom` (any light, switch or input_boolean) they are only there while
  it is on. A fan under the heat pump's display turns
  with the compressor: faster as it speeds up, still when it is off (the pump
  reports no fan speed of its own), with the compressor's rpm under it. The drawing
  also has a few jokes that follow the values: the bather shivers and goes blue
  below 38 °C hot water and turns pink and steams from 48 °C; a cat sleeps on the
  radiator and stalks off when the supply falls 5 °C under the desired; the display
  smiles at a COP of 3 or more, looks worried from 2, sweats below 2 and sleeps
  while the compressor stands still; above 2000 rpm the heat pump shakes and its fan
  blows the foam off the bather's head; a mole pops up in the garden, in earmuffs
  and a scarf when the colder brine is below −3 °C; an active alarm puts a siren on the heat
  pump and sets the window person waving both arms; the window person wears a hat
  below −3 °C outdoors and a blanket at a demand of 50 or more. After midnight and
  until 6 the windows go dark, z's rise from the house and the bather yawns; on
  1 April everything flows backwards. At Christmas Santa is stuck in the chimney,
  and at Halloween a ghost haunts the other window. Five quick taps on the bather
  close the shower curtain (taps on him do not open the hot water, and a double-click
  on him does not zoom), a rubber duck bobs when zoomed in on, a bird on the
  transformer cable flies off above 2 kW and bristles when stared at, and a tap on
  the moon makes it wink. With `weather: open_meteo` the sky over
  the trees shows Open-Meteo's current condition — sun, cloud, rain or snow, and a
  moon at night — and the garden shows the weather too: sun rays, a warm glow and
  short shadows on a clear day (softer when partly cloudy), drizzle, rain or a downpour
  falling (slanted by the wind, with splashes), lightning in a thunderstorm, snow
  settling on the ground and the roof, drifting fog, and the fir swaying harder the
  stronger the wind, with leaves blowing past from 30 km/h. It is one request for the
  condition, day or night and the wind speed, cached for 15 minutes; the home
  coordinates are sent there, or set `latitude`/`longitude` on the card. With a power meter chosen in the options (*Varmepumpens eleffekt*)
  the card also draws the supply: a pole with a transformer and a cable to the
  house, flowing while the pump draws power above 60 W. The garden then follows the
  date: from 1 to 26 December it has snow, a star, lights on the fir, icicles and
  warm windows; from 31 December to 5 January there are fireworks over it; from 24
  to 31 October a pumpkin sits on the fir, a skeleton lies in the soil and the
  windows glow. `theme: christmas|newyear|halloween|none` picks one by hand (an
  explicit `theme` wins over the date), and the older `christmas: true|false` still
  forces Christmas on or off. The drawing zooms: a double-click (or a pinch on a
  touch screen) jumps in on that spot, the wheel and a pinch scale it around the
  pointer once it is in, a drag pans, and a double-click again (or the round button
  in the header) fits it back — so the garden, the house or a single value can be
  seen close up. At the whole drawing the wheel still scrolls the dashboard. Its
  visual editor sets the heat pump (with more than one bridge), the title, the
  weather, the coordinates, the theme, the bathroom light and the language.
* `custom:klimadan-n10c-heating-card`: centralvarme on/off, supply/return/desired/
  outdoor, and the heating curve (shift, 0 °C point, min/max, varmestop) with +/−.
* `custom:klimadan-n10c-hotwater-card`: brugsvand on/off, the tank (VV, top,
  bottom) and start/slut temperature with +/−.
* `custom:klimadan-n10c-alarm-card`: active alarms with *Nulstil alle* (asks
  first) and the alarm history with *Hent*. Its visual editor sets the title and
  language (da/en).
* `custom:klimadan-n10c-calendar-card`: the heat pump's three week calendars as a
  week of hours (blokering, stop brugsvand, sænkning; the week starts Monday, today
  is marked). Click or drag across the hours, then *Gem*: each changed day is written
  with `set_calendar_day`, one job per day, and the card shows the day the bridge
  reads back. *Fortryd* drops the changes, *Læs kalendere* reads the calendars from
  the board again (21 quiet windows), and the switch is *Benyt
  kalenderindstillinger* — while it is off the card says the calendars do nothing.
  `calendar: 1|2|3` is the one it opens with (default 1); the visual editor sets the
  title, that calendar and the language.
* `custom:klimadan-n10c-graph-card`: a few values over the last hours, drawn from the
  recorder's 5-minute statistics (the history where a series has none): up to four
  lines with a big live value on top, a legend, a tooltip under the pointer, and the
  switches/settings under the graph. `preset: heating|hotwater|brine|liquid`, or
  `series:` a list of translation keys, `{key, name, color}` or `{entity: sensor.x}`;
  `hours` is the window (default 6). `controls` chooses the rows under the graph:
  omitted gives the preset's (heating: Centralvarme, Ønsket fremløb, Forskydning;
  hotwater: Brugsvand, Start, Slut), `[]` gives none, or a list of keys/entities and
  `{key, title, icon, control: switch|number|read, signed}` objects.
* `custom:klimadan-n10c-usage-card`: electricity use (kWh), cost and heat delivered
  for today, this week, this year or a chosen range, picked in the card's header
  (*Dag / Uge / År / Periode*; *Periode* shows a from and a to date, both days
  included). `period: day|week|year|range` sets the one it opens with (default
  `day`), `days` the length of the range it starts with (default 14, up to today).
  With the average price and heat ÷ electricity, bars per hour / day / month (kWh
  or cost; a range gets hours up to 2 days, days up to 62, else months) and the
  period before (yesterday, last week, last year, the same number of days before
  the range). Read from Home Assistant's long-term statistics of *Elforbrug*,
  *Varmeenergi* and *Elomkostning i år* (from local midnight in the browser's time
  zone, weeks from Monday), every 5 minutes. The cost needs the price entity in the
  options. The kWh is the estimate heat ÷ COP; with a power meter that has its own
  kWh counter, set it as `entities: {energy_el: sensor.x}`. Hover a bar for its
  period and value. Each bar is split by the estimated electricity the central
  heating and the hot water used in that period (*Elforbrug centralvarme* and
  *Elforbrug brugsvand*); in the cost view the parts are the cost of that
  electricity. The legend under the chart and the hover box name the two parts.
  `language: da|en` forces the card's texts (default: Home Assistant's language).

## A dashboard like the display

The graph card is the piece for a dashboard laid out like the display's own pages
(`dashboard.md` has the full example):

```yaml
cards:
  - type: custom:klimadan-n10c-graph-card
    title: Centralvarme
    preset: heating
    hours: 6
  - type: custom:klimadan-n10c-graph-card
    title: Varmtvandsbeholder
    preset: hotwater
    hours: 6
```

## Options common to the cards

The +/− buttons write once, 1.5 s after the last click, through the number entity,
so each change is one job on the bus. Options: `device` (with more than one
bridge), `title`, `language: da|en` (default Home Assistant's language), and
`entities` (`varme_frem: sensor.x` …) to override an entity. On the alarm card
`language` also picks the alarm names; without it they follow the language chosen
when the integration was added, while the card's own labels follow Home
Assistant's.
The cards find theirs by translation key (`setting_<index>`, `vv`, `alarm_aktiv` …).
Click a value for its history.
