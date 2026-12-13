"""Klimadan Nordic Modbus Bridge selects: heat pump operating mode (device setting 0) and
the Smart Grid mode on the bridge's SG1/SG2 relays."""
from __future__ import annotations

from homeassistant.components.select import SelectEntity
from homeassistant.core import HomeAssistant
from homeassistant.helpers.entity_platform import AddEntitiesCallback

from . import KlimadanNordicModbusBridgeConfigEntry, KlimadanNordicModbusBridgeHub
from .entity import KlimadanNordicModbusBridgeEntity

# Option labels per klimadan-firmware docs/analysis/ui.md §5.3 (g_20000078 base 0x1E).
MODES = {0: "OFF", 1: "Automatisk", 2: "Nødvarme", 3: "Manuel"}

# Smart Grid mode -> (SG1, SG2), hardware/bridge/DESIGN.md (K3 / K4).
SG_MODES = {
    "Normal": (False, False),
    "Boost": (True, True),
    "EVU": (True, False),
    "Comfort": (False, True),
}


async def async_setup_entry(
    hass: HomeAssistant, entry: KlimadanNordicModbusBridgeConfigEntry, async_add_entities: AddEntitiesCallback
) -> None:
    hub: KlimadanNordicModbusBridgeHub = entry.runtime_data
    async_add_entities([ModeSelect(hub, entry), SGModeSelect(hub, entry)])


class ModeSelect(KlimadanNordicModbusBridgeEntity, SelectEntity):
    _attr_options = list(MODES.values())

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, hub.settings_co, "setting_0", "Varmepumpe indstillinger")

    @property
    def current_option(self) -> str | None:
        value = self.hub.setting(0)
        return None if value is None else MODES.get(value)

    async def async_select_option(self, option: str) -> None:
        value = next(k for k, v in MODES.items() if v == option)
        await self.hub.async_set_setting(0, value)


class SGModeSelect(KlimadanNordicModbusBridgeEntity, SelectEntity):
    """Normal / Boost / EVU / Comfort as a pair of SG relay states (/api/relay)."""

    _attr_options = list(SG_MODES)
    _attr_icon = "mdi:transmission-tower"

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, hub.state_co, "sg_mode", "Smart grid tilstand")

    @property
    def available(self) -> bool:
        """Only while the bridge reports both relays. The LilyGO build has none
        (firmware/README.md, Boards)."""
        data = self.coordinator.data or {}
        relays = data.get("relays") or {}
        return (super().available and data.get("board") != "lilygo"
                and "sg1" in relays and "sg2" in relays)

    @property
    def current_option(self) -> str | None:
        relays = (self.coordinator.data or {}).get("relays") or {}
        if "sg1" not in relays or "sg2" not in relays:
            return None
        pair = (bool(relays["sg1"]), bool(relays["sg2"]))
        return next(name for name, state in SG_MODES.items() if state == pair)

    async def async_select_option(self, option: str) -> None:
        sg1, sg2 = SG_MODES[option]
        await self.hub.async_set_relays(sg1, sg2)
