"""Energy counters from the heat pump's own read-outs (no meter on the bridge).

Heat: the board's `varmeeffekt` (kW, firmware/API.md) summed over time. Electricity:
an estimate, heat / `cop`, only while both are reported. Each counter can be limited
to one heat pump status (`varme`, `brugsvand`), so central heating and hot water are
counted apart. A left sum: an interval counts at the values read at its start, under
the status read then. Gaps longer than MAX_GAP_S (bridge or Home Assistant away)
count nothing rather than a guess.

The tank also heats while the board is in `varme`, through the heating loop, whenever the
supply is well above the tank (bus data 2026-12-09..11: the tank bottom gained 2 C per
10 minutes with the supply 10 C or more above it). That heat is hot water: TankGain
finds it and the counters move it from the central-heating to the hot-water figures
(shifted_kwh); the totals do not change.

Kept free of Home Assistant so it can be tested on its own (tests/).
"""
from __future__ import annotations

from collections import deque
from dataclasses import dataclass

MAX_GAP_S = 60.0  # the state is polled every 10 s (const.STATE_INTERVAL)


@dataclass(frozen=True)
class Sample:
    t: float                 # monotonic seconds
    power_kw: float | None   # varmeeffekt
    cop: float | None
    status: str | None       # status.name, e.g. varme, brugsvand
    # for TankGain; all optional (the energy sums above do not need them)
    valve: bool | None = None      # 3-way valve in the hot-water position; None unknown
    supply: float | None = None    # varme_frem, C
    top: float | None = None       # vv_top, C
    middle: float | None = None    # vv_middel
    bottom: float | None = None    # vv_bund


def interval_kwh(prev: Sample | None, now: float, kind: str, status: str | None) -> float:
    """kWh from prev to now. kind: 'heat' or 'el' (estimated); status None = any."""
    if prev is None or prev.power_kw is None:
        return 0.0
    dt = now - prev.t
    if dt <= 0 or dt > MAX_GAP_S:
        return 0.0
    if status is not None and prev.status != status:
        return 0.0
    power = estimated_el_kw(prev.power_kw, prev.cop) if kind == "el" \
        else max(prev.power_kw, 0.0)
    if not power:
        return 0.0
    return power * dt / 3600.0


def estimated_el_kw(heat_kw: float | None, cop: float | None) -> float | None:
    """Electrical power estimated as heat / COP; None if it cannot be told."""
    if heat_kw is None:
        return None
    heat = max(heat_kw, 0.0)
    if heat == 0.0:
        return 0.0
    # heat without a COP has no electricity figure: left out, not guessed
    if cop is None or cop <= 0:
        return None
    return heat / cop


# ---- tank heated through the heating loop -----------------------------------------

TANK_WINDOW_S = 600.0     # one judgement per 10 minutes of uninterrupted varme
TANK_MIN_GAP_C = 5.0      # supply minus tank bottom: below this the loop is not the source
TANK_DEADBAND_C = 0.3     # a smaller rise of the tank average is sensor noise
TANK_EDGE_N = 3           # readings averaged at each end of the window (30 s at 10 s)
_KWH_PER_L_C = 4.186 / 3600.0


def _mean(values) -> float:
    values = list(values)
    return sum(values) / len(values)


class TankGain:
    """The heat the tank gained from the heating loop, in 10 minute windows.

    A window is uninterrupted varme with the 3-way valve not in the hot-water position
    (unknown counts as heating), complete temperatures and no gap in the readings. At
    its end, if the supply was at least TANK_MIN_GAP_C above the tank bottom and the
    average of top, middle and bottom rose by at least TANK_DEADBAND_C, the rise times
    the tank's volume is the heat gained. It never exceeds what the heating counters
    counted in the window (so they cannot go backwards), and it is only a floor: a draw
    during the window takes heat out again.

    update() returns (heat_kwh, el_kwh) moved from heating to hot water, nonzero only
    when a window ends. el is heat / mean COP of the window (0 without a COP).
    """

    def __init__(self, liters: float) -> None:
        self._kwh_per_c = max(liters, 0.0) * _KWH_PER_L_C
        self.reset()

    def reset(self) -> None:
        self._last: Sample | None = None
        self._start_t = 0.0
        self._first: deque[tuple[float, float]] = deque(maxlen=TANK_EDGE_N)  # (avg, bottom)
        self._tail: deque[float] = deque(maxlen=TANK_EDGE_N)                  # avg
        self._supply: list[float] = []
        self._cop: list[float] = []
        self._heat = 0.0
        self._el = 0.0

    @staticmethod
    def _eligible(s: Sample) -> bool:
        return (s.status == "varme" and s.valve is not True and s.supply is not None
                and None not in (s.top, s.middle, s.bottom))

    def _begin(self, s: Sample) -> None:
        self.reset()
        self._add(s)
        self._start_t = s.t

    def _add(self, s: Sample) -> None:
        avg = (s.top + s.middle + s.bottom) / 3.0  # type: ignore[operator]
        if len(self._first) < TANK_EDGE_N:
            self._first.append((avg, s.bottom))  # type: ignore[arg-type]
        self._tail.append(avg)
        self._supply.append(s.supply)  # type: ignore[arg-type]
        if s.cop is not None and s.cop > 0:
            self._cop.append(s.cop)
        self._last = s

    def update(self, s: Sample) -> tuple[float, float]:
        if not self._kwh_per_c or not self._eligible(s):
            self.reset()
            return 0.0, 0.0
        last = self._last
        if last is None or s.t - last.t > MAX_GAP_S or s.t <= last.t:
            self._begin(s)
            return 0.0, 0.0
        self._heat += interval_kwh(last, s.t, "heat", "varme")
        self._el += interval_kwh(last, s.t, "el", "varme")
        self._add(s)
        if s.t - self._start_t < TANK_WINDOW_S:
            return 0.0, 0.0
        result = self._finish()
        self._begin(s)  # the next window starts where this one ended
        return result

    def _finish(self) -> tuple[float, float]:
        start_avg = _mean(a for a, _ in self._first)
        start_bottom = _mean(b for _, b in self._first)
        rise = _mean(self._tail) - start_avg
        if rise < TANK_DEADBAND_C or _mean(self._supply) - start_bottom < TANK_MIN_GAP_C:
            return 0.0, 0.0
        heat = min(rise * self._kwh_per_c, self._heat)
        el = min(heat / _mean(self._cop), self._el) if self._cop else 0.0
        return heat, el


def shifted_kwh(kind: str, status: str | None, gain: tuple[float, float]) -> float:
    """What a counter changes by when TankGain reports `gain` = (heat, el): the central
    heating counters (status 'varme') lose it, the hot-water counters ('brugsvand') get
    it, the totals (no status) stay as they are."""
    amount = gain[1] if kind == "el" else gain[0]
    if status == "varme":
        return -amount
    if status == "brugsvand":
        return amount
    return 0.0
