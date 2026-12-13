"""Klimadan Nordic Modbus Bridge switches: on/off device settings and the bridge's SG relays."""
from __future__ import annotations

from typing import Any

from homeassistant.components.switch import SwitchDeviceClass, SwitchEntity
from homeassistant.core import HomeAssistant
from homeassistant.helpers.entity_platform import AddEntitiesCallback

from . import KlimadanNordicModbusBridgeConfigEntry, KlimadanNordicModbusBridgeHub
from .entity import KlimadanNordicModbusBridgeEntity

# Device setting number -> name (values 0|1).
SETTING_SWITCHES = [
    (65, "Brugsvand"),
    (10, "Centralvarme"),
    (2, "Smart grid styring"),
    (3, "Tillad elpatron ved Boost"),
    (35, "Benyt kalenderindstillinger"),  # the three week calendars act only while on
]


async def async_setup_entry(
    hass: HomeAssistant, entry: KlimadanNordicModbusBridgeConfigEntry, async_add_entities: AddEntitiesCallback
) -> None:
    hub: KlimadanNordicModbusBridgeHub = entry.runtime_data
    entities: list[SwitchEntity] = [
        SettingSwitch(hub, entry, key, name) for key, name in SETTING_SWITCHES
    ]
    entities += [RelaySwitch(hub, entry, "sg1"), RelaySwitch(hub, entry, "sg2"),
                 ModeSwitch(hub, entry)]
    async_add_entities(entities)


class SettingSwitch(KlimadanNordicModbusBridgeEntity, SwitchEntity):
    _attr_device_class = SwitchDeviceClass.SWITCH

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry, key: int,
                 name: str) -> None:
        super().__init__(hub, hub.settings_co, f"setting_{key}", name)
        self._key = key

    @property
    def is_on(self) -> bool | None:
        value = self.hub.setting(self._key)
        return None if value is None else bool(value)

    async def async_turn_on(self, **kwargs: Any) -> None:
        await self.hub.async_set_setting(self._key, 1)

    async def async_turn_off(self, **kwargs: Any) -> None:
        await self.hub.async_set_setting(self._key, 0)


class RelaySwitch(KlimadanNordicModbusBridgeEntity, SwitchEntity):
    """SG1/SG2 on the bridge's own dry contacts (/api/relay)."""

    _attr_device_class = SwitchDeviceClass.SWITCH

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry,
                 name: str) -> None:
        super().__init__(hub, hub.state_co, f"relay_{name}", name.upper())
        self._name = name

    @property
    def available(self) -> bool:
        """Only while the bridge reports this relay. The LilyGO build has none
        (firmware/README.md, Boards)."""
        data = self.coordinator.data or {}
        relays = data.get("relays") or {}
        return super().available and data.get("board") != "lilygo" and self._name in relays

    @property
    def is_on(self) -> bool | None:
        relays = self.hub.state_co.data.get("relays", {}) if self.coordinator.data else None
        if relays is None or self._name not in relays:
            return None
        return bool(relays[self._name])

    async def async_turn_on(self, **kwargs: Any) -> None:
        await self.hub.async_set_relay(self._name, True)

    async def async_turn_off(self, **kwargs: Any) -> None:
        await self.hub.async_set_relay(self._name, False)


class ModeSwitch(KlimadanNordicModbusBridgeEntity, SwitchEntity):
    """Bridge mode on/off (POST /api/mode): on = the bridge is a second bus
    master (relays closed, the 'G' 18 read-outs are polled), off = bypass (the
    bridge only listens). The state is bus.mode from /api/state, the same value
    the *Bro* sensor shows. Unavailable on the LilyGO build, whose firmware
    refuses bridge mode (web.c h_mode: one transceiver, no relays)."""

    _attr_device_class = SwitchDeviceClass.SWITCH
    _attr_icon = "mdi:swap-horizontal"

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, hub.state_co, "mode_switch", "Bromode")

    @property
    def available(self) -> bool:
        data = self.coordinator.data or {}
        return super().available and data.get("board") != "lilygo"

    @property
    def is_on(self) -> bool | None:
        bus = self.coordinator.data.get("bus", {}) if self.coordinator.data else None
        mode = bus.get("mode") if bus else None
        return None if mode not in ("bypass", "bridge") else mode == "bridge"

    async def async_turn_on(self, **kwargs: Any) -> None:
        await self.hub.async_set_mode("bridge")

    async def async_turn_off(self, **kwargs: Any) -> None:
        await self.hub.async_set_mode("bypass")
