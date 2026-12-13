"""Decode the bridge's alarm payloads (data/alarm_codes.csv via alarm_texts.py)."""
from __future__ import annotations

from typing import Any

from .alarm_texts import ALARM_NAMES, EMPTY_LOG_TEXT, LOG_CODES, NONE_TEXT, UNKNOWN_TEXT

SLOTS = 10


def alarm_name(n: int, lang: str) -> str:
    """The bridge reports alarm indices n = the bit g - FIRST_BIT (0..111)."""
    names = ALARM_NAMES[lang]
    return (names[n] if 0 <= n < len(names) else "") or f"Alarm 0x{0x50 + n:02x}"


def active_alarms(active: list[int] | None, lang: str) -> list[str]:
    return [alarm_name(n, lang) for n in active or []]


def alarm_state(active: list[int] | None, lang: str) -> str:
    names = active_alarms(active, lang)
    return (", ".join(names) if names else NONE_TEXT[lang])[:255].rstrip()


def alarm_log(slots: list[Any], lang: str) -> list[dict[str, Any]]:
    """Alarm log from /api/alarmlog: 10 slots [marker, code, hour, minute, day, month],
    newest first. marker 0 is the next slot to be overwritten (the oldest entry), so
    the newest entry is the slot before it."""
    entries = []
    for i in range(SLOTS):
        slot = slots[i] if i < len(slots) else None
        values = [_int(v) for v in slot] if slot else []  # null = not fetched yet
        entries.append((values + [0] * 6)[:6])

    newest = 0
    for i, entry in enumerate(entries):
        if entry[0] == 0:
            newest = (SLOTS - 1 if entries[SLOTS - 1][1] else -1) if i == 0 else i - 1
            break
    if newest < 0:
        return []

    out = []
    for n in range(SLOTS):
        slot = (newest - n) % SLOTS
        marker, code, hour, minute, day, month = entries[slot]
        if code == 0:
            break
        out.append({
            "slot": slot,
            "time": f"{day:02d}/{month:02d} {hour:02d}:{minute:02d}",
            "code": code,
            "text": LOG_CODES[lang].get(code, f"{UNKNOWN_TEXT[lang]} {code}"),
        })
        if marker == 0:
            break
    return out


def alarm_log_state(log: list[dict[str, Any]], lang: str) -> str:
    return (f"{log[0]['time']} {log[0]['text']}" if log else EMPTY_LOG_TEXT[lang])[:255].rstrip()


def _int(value: Any) -> int:
    try:
        return int(value)
    except (TypeError, ValueError):
        return 0
