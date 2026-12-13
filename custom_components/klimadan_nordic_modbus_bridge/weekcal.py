"""The heat pump's three week calendars (firmware/API.md /api/settings "calendar").

21 hour masks: index n = (calendar - 1) * 7 + day, day 0 = Monday ... 6 = Sunday, bit h
= hour h (0..23). Kept free of Home Assistant imports so it can be tested on its own.
"""
from __future__ import annotations

CALENDARS = {
    1: "Blokering af varmepumpe drift",
    2: "Stop produktion af brugsvand",
    3: "Tidsbestemt sænkning af varmekurven",
}
DAYS = ["monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"]
ALL_HOURS = 0xFFFFFF


def index(calendar: int, day: int) -> int:
    """Position of (calendar 1..3, day 0..6) in the 21-entry list."""
    if calendar not in CALENDARS or not 0 <= day <= 6:
        raise ValueError("calendar 1..3, day 0..6")
    return (calendar - 1) * 7 + day


def parse_hours(text: str) -> int:
    """'0-3, 20-23, 7' -> mask (ranges are inclusive); '' or 'none'/'ingen' -> 0."""
    text = text.strip().lower()
    if text in ("", "none", "ingen", "-"):
        return 0
    if text in ("all", "alle", "0-23"):
        return ALL_HOURS
    mask = 0
    for part in text.replace(";", ",").split(","):
        part = part.strip()
        if not part:
            continue
        if "-" in part:
            lo_s, hi_s = part.split("-", 1)
            lo, hi = int(lo_s), int(hi_s)
        else:
            lo = hi = int(part)
        if not (0 <= lo <= 23 and 0 <= hi <= 23 and lo <= hi):
            raise ValueError(f"hour range '{part}' is not within 0-23")
        for hour in range(lo, hi + 1):
            mask |= 1 << hour
    return mask


def format_hours(mask: int) -> str:
    """Mask -> '00-03, 20-23' (the empty mask gives '')."""
    out = []
    hour = 0
    while hour < 24:
        if mask >> hour & 1:
            start = hour
            while hour + 1 < 24 and mask >> (hour + 1) & 1:
                hour += 1
            out.append(f"{start:02d}" if start == hour else f"{start:02d}-{hour:02d}")
        hour += 1
    return ", ".join(out)
