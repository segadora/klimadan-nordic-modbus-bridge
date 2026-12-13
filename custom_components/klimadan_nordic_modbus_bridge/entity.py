"""Base entity for the Klimadan Nordic Modbus Bridge integration, driven by one coordinator."""
from __future__ import annotations

from homeassistant.helpers.update_coordinator import CoordinatorEntity, DataUpdateCoordinator

from . import KlimadanNordicModbusBridgeHub


class KlimadanNordicModbusBridgeEntity(CoordinatorEntity):
    """Entity updated from one of the hub's coordinators."""

    _attr_has_entity_name = True

    def __init__(
        self, hub: KlimadanNordicModbusBridgeHub, coordinator: DataUpdateCoordinator, key: str, name: str
    ) -> None:
        super().__init__(coordinator)
        self.hub = hub
        self._attr_unique_id = f"{hub.unique_id}_{key}"
        self._attr_name = name
        # the Lovelace cards (frontend/) find their entities by it, e.g. setting_65;
        # the name stays _attr_name, which wins over a translation
        self._attr_translation_key = key
        self._attr_device_info = hub.device_info
