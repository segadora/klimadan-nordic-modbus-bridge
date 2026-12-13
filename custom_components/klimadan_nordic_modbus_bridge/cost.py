"""Running cost of the heat pump: electrical power times a price, summed over time.

The price comes from an entity the owner picks in the integration's options (a Nord
Pool / Energi Data Service sensor, an input_number, ...). The electrical power is a
power meter on the heat pump if one is picked there too (W or kW), else the estimate
heat / COP (energy.py). Each interval counts at the power and price read at its start
(a left sum, as in energy.py). An interval without a usable power or price, or longer
than MAX_GAP_S, counts nothing rather than a guess.

Costs are kept per day, month and year, in Home Assistant's local time. The interval
that crosses midnight is counted in the new period.

Kept free of Home Assistant so it can be tested on its own.
"""
from __future__ import annotations

import math
from dataclasses import dataclass
from datetime import datetime

from .energy import MAX_GAP_S

PERIODS = ("day", "month", "year")

# price per these units -> factor to a price per kWh
_ENERGY_UNITS = {"wh": 1000.0, "kwh": 1.0, "mwh": 0.001}
# power in these units -> factor to kW
_POWER_UNITS = {"w": 0.001, "kw": 1.0, "mw": 1000.0}


@dataclass(frozen=True)
class CostSample:
    t: float               # monotonic seconds
    el_kw: float | None    # electrical power
    price: float | None    # per kWh


def period_start(now: datetime, period: str) -> datetime:
    """Start of the day, month or year that holds now (same tzinfo)."""
    start = now.replace(hour=0, minute=0, second=0, microsecond=0)
    if period == "day":
        return start
    if period == "month":
        return start.replace(day=1)
    if period == "year":
        return start.replace(month=1, day=1)
    raise ValueError(period)


def _number(state: str | None) -> float | None:
    try:
        value = float(state)  # type: ignore[arg-type]
    except (TypeError, ValueError):
        return None
    return value if math.isfinite(value) else None


def parse_price_unit(unit: str | None) -> tuple[str | None, float] | None:
    """('DKK', factor) for 'DKK/kWh', 'DKK/MWh', ...: price * factor = per kWh.

    A unit without '/' (or none) is taken as a price per kWh with no currency.
    None if the unit names a denominator that is not energy (e.g. 'DKK/h').
    """
    if not unit or "/" not in unit:
        return (unit.strip() or None) if unit else None, 1.0
    currency, per = (s.strip() for s in unit.rsplit("/", 1))
    factor = _ENERGY_UNITS.get(per.lower())
    if factor is None:
        return None
    return currency or None, factor


def price_per_kwh(state: str | None, unit: str | None) -> float | None:
    """The price entity's state as a price per kWh, None if it is not a number."""
    parsed = parse_price_unit(unit)
    price = _number(state)
    if parsed is None or price is None:
        return None
    # negative prices are real (spot market) and stay negative
    return price * parsed[1]


def power_kw(state: str | None, unit: str | None) -> float | None:
    """A power entity's state in kW; None if not a number or not a power unit.

    The sign is ignored: a meter can report the heat pump's draw as negative (owner,
    2026-11-16: e.g. a clamp the other way round), and the heat pump never delivers
    electricity, so -1200 W and 1200 W are the same 1.2 kW.
    """
    factor = _POWER_UNITS.get((unit or "").strip().lower())
    value = _number(state)
    if factor is None or value is None:
        return None
    return abs(value * factor)


def interval_cost(prev: CostSample | None, now: float) -> float:
    """Cost from prev to now, at prev's power and price."""
    if prev is None or prev.el_kw is None or prev.price is None:
        return 0.0
    dt = now - prev.t
    if dt <= 0 or dt > MAX_GAP_S:
        return 0.0
    return prev.el_kw * dt / 3600.0 * prev.price
