"""Klimadan Nordic Modbus Bridge binary sensors."""
from __future__ import annotations

from homeassistant.components.binary_sensor import BinarySensorDeviceClass, BinarySensorEntity
from homeassistant.core import HomeAssistant
from homeassistant.helpers.entity_platform import AddEntitiesCallback

from . import KlimadanNordicModbusBridgeConfigEntry, KlimadanNordicModbusBridgeHub
from .alarms import active_alarms
from .entity import KlimadanNordicModbusBridgeEntity


async def async_setup_entry(
    hass: HomeAssistant, entry: KlimadanNordicModbusBridgeConfigEntry, async_add_entities: AddEntitiesCallback
) -> None:
    hub: KlimadanNordicModbusBridgeHub = entry.runtime_data
    async_add_entities([AlarmActiveSensor(hub, entry), VentilSensor(hub, entry),
                        VarmeProduktionSensor(hub, entry)])


class MaskBitSensor(KlimadanNordicModbusBridgeEntity, BinarySensorEntity):
    """One bit of the board's relay/output word ('B' 01 01, /api/state
    raw.output_mask). The bit is only trusted while the mask is fresh (the same
    gate as the raw Udgange sensor in sensor.py); otherwise the sensor is
    unknown, never a stale on/off. Which bit is which output was measured from
    the raw bus frames over 2026-12-09, not from the spec, which only infers."""

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry,
                 key: str, name: str, bit: int) -> None:
        super().__init__(hub, hub.state_co, key, name)
        self._bit = bit

    def _on(self) -> bool | None:
        raw = (self.coordinator.data or {}).get("raw") or {}
        age = (raw.get("age_s") or {}).get("outmask")
        mask = raw.get("output_mask")
        if not isinstance(age, int) or age < 0 or not isinstance(mask, int):
            return None
        return bool(mask >> self._bit & 1)

    @property
    def is_on(self) -> bool | None:
        return self._on()


class VentilSensor(MaskBitSensor):
    """The 3-way (reversing) valve, output_mask bit 4: off = central-heating
    position, on = hot-water position. It also moves during the board's
    motionering exercise."""

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "ventil", "3-vejs ventil", 4)
        self._attr_icon = "mdi:valve"


class VarmeProduktionSensor(MaskBitSensor):
    """The heat-production relay, output_mask bit 1: on while the compressor is
    enabled, in both varme and brugsvand; off in standby (about 32 s after the
    status byte, pump run-on)."""

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "varme_produktion", "Varmeproduktion", 1)
        self._attr_icon = "mdi:heat-pump"


class AlarmActiveSensor(KlimadanNordicModbusBridgeEntity, BinarySensorEntity):
    _attr_device_class = BinarySensorDeviceClass.PROBLEM

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, hub.state_co, "alarm_aktiv", "Alarm aktiv")

    @property
    def is_on(self) -> bool | None:
        alarms = self.hub.alarms
        if not self.hub.state_co.data or "active" not in alarms:
            return None
        return bool(active_alarms(alarms.get("active"), self.hub.language))
