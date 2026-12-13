"""Klimadan Nordic Modbus Bridge buttons: refresh settings, fetch/clear it and reset all alarms."""
from __future__ import annotations

from homeassistant.components.button import ButtonDeviceClass, ButtonEntity
from homeassistant.core import HomeAssistant
from homeassistant.helpers.entity_platform import AddEntitiesCallback

from . import KlimadanNordicModbusBridgeConfigEntry, KlimadanNordicModbusBridgeHub
from .entity import KlimadanNordicModbusBridgeEntity


async def async_setup_entry(
    hass: HomeAssistant, entry: KlimadanNordicModbusBridgeConfigEntry, async_add_entities: AddEntitiesCallback
) -> None:
    hub: KlimadanNordicModbusBridgeHub = entry.runtime_data
    async_add_entities([
        RefreshButton(hub, entry),
        FetchAlarmLogButton(hub, entry),
        ClearAlarmLogButton(hub, entry),
        ResetAlarmsButton(hub, entry),
        ReadCalendarsButton(hub, entry),
    ])


class BridgeButton(KlimadanNordicModbusBridgeEntity, ButtonEntity):
    """Base: the button entities follow the settings coordinator (writes live there)."""

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry, key: str,
                 name: str, device_class: ButtonDeviceClass | None = None,
                 icon: str | None = None) -> None:
        super().__init__(hub, hub.settings_co, key, name)
        self._attr_device_class = device_class
        self._attr_icon = icon


class RefreshButton(BridgeButton):
    """Re-reads every setting from the board (one per quiet window, ~2 min)."""

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "opdater", "Opdater", ButtonDeviceClass.UPDATE)

    async def async_press(self) -> None:
        await self.hub.async_refresh_settings()


class FetchAlarmLogButton(BridgeButton):
    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "hent_alarmlog", "Hent alarmhistorik",
                         icon="mdi:refresh")

    async def async_press(self) -> None:
        await self.hub.async_fetch_alarmlog()


class ClearAlarmLogButton(BridgeButton):
    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "slet_alarmlog", "Slet alarmhistorik",
                         icon="mdi:delete-outline")

    async def async_press(self) -> None:
        await self.hub.async_clear_alarmlog()


class ResetAlarmsButton(BridgeButton):
    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "nulstil_alarmer", "Nulstil alarmer",
                         icon="mdi:alarm-light-off-outline")

    async def async_press(self) -> None:
        await self.hub.async_reset_alarms()


class ReadCalendarsButton(BridgeButton):
    """Re-reads the three week calendars from the board (21 quiet windows, ~3 s)."""

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "laes_kalendere", "Læs kalendere",
                         icon="mdi:calendar-refresh")

    async def async_press(self) -> None:
        await self.hub.async_refresh_calendars()
