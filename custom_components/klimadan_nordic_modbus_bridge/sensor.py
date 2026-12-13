"""Klimadan Nordic Modbus Bridge sensors: temperatures, COP/SCOP, outputs, pressures, alarms."""
from __future__ import annotations

import logging
import time
from typing import Any

from homeassistant.components.sensor import (
    RestoreSensor,
    SensorDeviceClass,
    SensorEntity,
    SensorStateClass,
)
from homeassistant.const import PERCENTAGE, REVOLUTIONS_PER_MINUTE, EntityCategory, \
    UnitOfElectricCurrent, UnitOfEnergy, UnitOfPower, UnitOfPressure, UnitOfTemperature
from homeassistant.core import HomeAssistant, callback
from homeassistant.helpers.entity_platform import AddEntitiesCallback
from homeassistant.helpers.event import async_track_state_change_event, \
    async_track_time_change, async_track_time_interval
from homeassistant.util import dt as dt_util

from . import KlimadanNordicModbusBridgeConfigEntry, KlimadanNordicModbusBridgeHub, weekcal
from .alarms import active_alarms, alarm_log, alarm_log_state, alarm_state
from .const import CONF_POWER_ENTITY, CONF_PRICE_ENTITY, CONF_TANK_LITERS, \
    DEFAULT_TANK_LITERS, DOMAIN, STALE_AFTER_S, STATE_INTERVAL
from .cost import CostSample, interval_cost, period_start, power_kw, price_per_kwh
from .energy import Sample, TankGain, estimated_el_kw, interval_kwh, shifted_kwh
from .entity import KlimadanNordicModbusBridgeEntity

# /api/state values: (key, name, unit, device class, precision). None = plain number.
VALUE_SENSORS: tuple[tuple[str, str, str | None, SensorDeviceClass | None, int | None], ...] = [
    ("varme_frem", "Varme frem", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 1),
    ("varme_retur", "Varme retur", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 1),
    ("system_frem", "System frem", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 1),
    ("vv_top", "VV top", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 1),
    ("vv_bund", "VV bund", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 1),
    # the heat pump's own hot-water value (the display's home screen), not the mean of
    # top and bottom that the bridge computes (vv_middel); new unique id value_vv
    ("vv", "VV", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 1),
    ("ude", "Ude", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 1),
    ("brine_frem", "Brine ind", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 1),
    ("brine_retur", "Brine ud", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 1),
    ("sugeroer", "Sugerør", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 2),
    ("vaeske", "Væske", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 2),
    ("trykroer", "Trykrør", UnitOfTemperature.CELSIUS, SensorDeviceClass.TEMPERATURE, 2),
    ("oensket_fremloeb", "Ønsket fremløb", UnitOfTemperature.CELSIUS,
     SensorDeviceClass.TEMPERATURE, 1),
    ("behov", "Varme behov", None, None, 1),
    ("tryk_1", "Fordampningstryk", UnitOfPressure.BAR, SensorDeviceClass.PRESSURE, 2),
    ("tryk_2", "Kondenseringstryk", UnitOfPressure.BAR, SensorDeviceClass.PRESSURE, 2),
    ("cop", "COP", None, None, 2),
    ("scop", "SCOP", None, None, 2),
    ("varmeeffekt", "Varmeeffekt", UnitOfPower.KILO_WATT, SensorDeviceClass.POWER, 2),
    ("kompressor_hastighed", "Kompressor hastighed", REVOLUTIONS_PER_MINUTE, None, 0),
    ("varmepumpe_hastighed", "Varme pumpe hastighed", PERCENTAGE, None, 0),
    ("koldpumpe_hastighed", "Kold pumpe hastighed", PERCENTAGE, None, 0),
    # 'G' 18 read-outs (the display's "Udlæsninger" 3/4), read by the bridge once a minute
    ("exv_aabning", "Exv åbningsgrad", PERCENTAGE, None, 2),
    ("overhedning", "Overhedning", "K", None, 2),  # a difference: no temperature class
    ("komp_overhedning", "Komp overhedning", "K", None, 2),
    ("fordampning_temp", "Fordampning temp", UnitOfTemperature.CELSIUS,
     SensorDeviceClass.TEMPERATURE, 2),
    ("kondensering_temp", "Kondensering temp", UnitOfTemperature.CELSIUS,
     SensorDeviceClass.TEMPERATURE, 2),
    ("kompressor_stroem", "Kompressor strøm", UnitOfElectricCurrent.AMPERE,
     SensorDeviceClass.CURRENT, 2),
    ("inverter_stroem", "Inverter strøm", UnitOfElectricCurrent.AMPERE,
     SensorDeviceClass.CURRENT, 2),
    ("inverter_ipm_temp", "Inverter IPM temp", UnitOfTemperature.CELSIUS,
     SensorDeviceClass.TEMPERATURE, 2),
    ("inverter_motor_temp", "Inverter/motor temp", UnitOfTemperature.CELSIUS,
     SensorDeviceClass.TEMPERATURE, 2),
]

# 'G' 18 status codes, meaning unknown (docs §5 'G'): diagnostic entities
DIAG_SENSORS = [
    ("sec_status", "SEC Board status"),
    ("hastighed_status", "Hastighed status"),
    ("drev_status", "Drev status"),
    ("drev_hast_status", "Drev hast. status"),
]

STATUS = {
    0: "noConnection", 1: "off", 2: "standby", 3: "varme", 4: "brugsvand",
    5: "frost", 6: "evuLock", 7: "motionering", 8: "manuel", 9: "pcbTest",
}


async def async_setup_entry(
    hass: HomeAssistant, entry: KlimadanNordicModbusBridgeConfigEntry, async_add_entities: AddEntitiesCallback
) -> None:
    hub: KlimadanNordicModbusBridgeHub = entry.runtime_data
    entities: list[SensorEntity] = [
        ValueSensor(hub, entry, key, name, unit, device_class, precision)
        for key, name, unit, device_class, precision in VALUE_SENSORS
    ]
    entities += [DiagValueSensor(hub, entry, key, name, None, None, 0)
                 for key, name in DIAG_SENSORS]
    entities.append(HeatPumpStatusSensor(hub, entry))
    entities.append(OutputMaskSensor(hub, entry))
    entities += [ModeSensor(hub, entry), UpTimeSensor(hub, entry)]
    entities += [AlarmSensor(hub, entry), AlarmLogSensor(hub, entry)]
    entities += [CalendarSensor(hub, entry, cal) for cal in weekcal.CALENDARS]
    tank_liters = hub.options.get(CONF_TANK_LITERS, DEFAULT_TANK_LITERS)
    entities += [EnergySensor(hub, entry, *spec, tank_liters=tank_liters)
                 for spec in ENERGY_SENSORS]
    entities.append(ElPowerSensor(hub, entry, hub.options.get(CONF_POWER_ENTITY)))
    # cost: only with a price entity chosen in the options (config_flow.py)
    if price_entity := hub.options.get(CONF_PRICE_ENTITY):
        power_entity = hub.options.get(CONF_POWER_ENTITY)
        entities += [CostSensor(hub, entry, price_entity, power_entity, *spec)
                     for spec in COST_SENSORS]
    async_add_entities(entities)


class StateEntity(KlimadanNordicModbusBridgeEntity):
    """Base: one value of /api/state, through the state coordinator."""

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry, key: str,
                 name: str) -> None:
        super().__init__(hub, hub.state_co, key, name)
        self._key = key


class ValueSensor(StateEntity, SensorEntity):
    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry, key: str,
                 name: str, unit: str | None, device_class: SensorDeviceClass | None,
                 precision: int | None) -> None:
        super().__init__(hub, entry, f"value_{key}", name)
        self._value_key = key  # self._key is the prefixed unique-id key
        # the /api/state name (vv, not value_vv), as the cards look it up
        self._attr_translation_key = key
        if unit:
            self._attr_native_unit_of_measurement = unit
        if device_class:
            self._attr_device_class = device_class
        if precision is not None:
            self._attr_suggested_display_precision = precision
        self._precision = precision
        # long-term statistics (hourly mean/min/max) beyond the recorder's ~10 days
        self._attr_state_class = SensorStateClass.MEASUREMENT

    @property
    def native_value(self) -> float | None:
        value = self.hub.values.get(self._value_key)
        if value is None:
            return None
        return round(float(value), self._precision or 2)


class DiagValueSensor(ValueSensor):
    """A raw status code from the bridge, under Diagnostic."""

    _attr_entity_category = EntityCategory.DIAGNOSTIC
    def __init__(self, *args: Any) -> None:
        super().__init__(*args)
        self._attr_state_class = None  # a code, not a measurement: no statistics

    @property
    def native_value(self) -> int | None:
        value = self.hub.values.get(self._value_key)
        return None if value is None else int(value)


def readings_stale(state: dict[str, Any]) -> bool:
    """The temperature or pump speed frames never seen, or older than STALE_AFTER_S."""
    age = (state.get("raw") or {}).get("age_s") or {}
    return any(not isinstance(age.get(g), int) or age[g] < 0 or age[g] > STALE_AFTER_S
               for g in ("temp", "pwm"))


class HeatPumpStatusSensor(StateEntity, SensorEntity):
    _attr_device_class = SensorDeviceClass.ENUM
    _attr_options = list(STATUS.values())

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "status", "Status")

    @property
    def native_value(self) -> str | None:
        status = self.hub.state_co.data.get("status", {}) if self.coordinator.data else None
        return status.get("name") if status else None

    @property
    def extra_state_attributes(self) -> dict[str, Any] | None:
        """gamle_data: the bridge answers, but has not seen the heat pump's readings
        (temperatures, pump speeds) for STALE_AFTER_S; the diagram card greys out."""
        if not self.coordinator.data:
            return None
        return {"gamle_data": readings_stale(self.coordinator.data)}


def output_bits(mask: int) -> list[int]:
    """The numbers of the bits set in a 16-bit output mask, lowest first."""
    return [bit for bit in range(16) if mask >> bit & 1]


class OutputMaskSensor(StateEntity, SensorEntity):
    """The board's relay/output bit mask ('B' 01 01, /api/state raw.output_mask), as
    received. Which bit drives which output (e.g. the 3-way valve) is not in the spec
    (klimadan-firmware variables.csv: inferred), so no bit is named here; the history
    is for finding that out. No state until the bridge has seen the frame."""

    _attr_entity_category = EntityCategory.DIAGNOSTIC
    _attr_icon = "mdi:electric-switch"

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "output_mask", "Udgange (rå)")

    def _mask(self) -> int | None:
        raw = (self.coordinator.data or {}).get("raw") or {}
        age = (raw.get("age_s") or {}).get("outmask")
        mask = raw.get("output_mask")
        if not isinstance(age, int) or age < 0 or not isinstance(mask, int):
            return None
        return mask

    @property
    def native_value(self) -> int | None:
        return self._mask()

    @property
    def extra_state_attributes(self) -> dict[str, Any] | None:
        mask = self._mask()
        if mask is None:
            return None
        return {"hex": f"0x{mask:04X}", "bits": output_bits(mask)}


class ModeSensor(StateEntity, SensorEntity):
    """How the bridge sits on the bus right now (bypass = second master)."""

    _attr_device_class = SensorDeviceClass.ENUM
    _attr_icon = "mdi:swap-horizontal"

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "mode", "Bro")
        self._attr_options = ["bypass", "bridge"]

    @property
    def native_value(self) -> str | None:
        bus = self.hub.state_co.data.get("bus", {}) if self.coordinator.data else None
        return bus.get("mode") if bus else None


class UpTimeSensor(StateEntity, SensorEntity):
    _attr_icon = "mdi:decimal-comma"

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "uptime", "Bro opetid")
        self._attr_native_unit_of_measurement = "s"

    @property
    def native_value(self) -> int | None:
        data = self.hub.state_co.data or {}
        return data.get("uptime_s")


class AlarmSensor(StateEntity, SensorEntity):
    """Aktuelle alarmer, comma separated with the language names."""

    _attr_icon = "mdi:alert-circle-outline"

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, entry, "alarm", "Aktuelle alarmer")

    @property
    def native_value(self) -> str | None:
        alarms = self.hub.alarms
        if not self.coordinator.data or "active" not in alarms:
            return None
        return alarm_state(alarms.get("active"), self.hub.language)

    @property
    def extra_state_attributes(self) -> dict[str, Any] | None:
        if not self.coordinator.data:
            return None
        active = self.hub.alarms.get("active")
        by = {lang: active_alarms(active, lang) for lang in ("DK", "EN", "DE")}
        correct = by.get(self.hub.language, by["EN"])
        return {"alarmer": correct, "antal": len(correct),
                "alarmer_da": by["DK"], "alarmer_en": by["EN"], "alarmer_de": by["DE"]}


class AlarmLogSensor(KlimadanNordicModbusBridgeEntity, SensorEntity):
    """Alarmhistorik, read from its own coordinator (slower)."""

    _attr_icon = "mdi:clipboard-text-clock-outline"

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        super().__init__(hub, hub.alarmlog_co, "alarmlog", "Alarmhistorik")

    def _slots(self) -> list[Any] | None:
        """None until the bridge has fetched the log ('L' 01): every slot is null."""
        slots = (self.coordinator.data or {}).get("slots")
        return slots if slots and any(s is not None for s in slots) else None

    @property
    def native_value(self) -> str | None:
        if self._slots() is None:
            return None
        log = alarm_log(self._slots(), self.hub.language)
        return alarm_log_state(log, self.hub.language)

    @property
    def extra_state_attributes(self) -> dict[str, Any] | None:
        payload = self.coordinator.data or {}
        if self._slots() is None:
            return None
        slots = payload.get("slots", [])
        by = {lang: alarm_log(slots, lang) for lang in ("DK", "EN", "DE")}
        log = by.get(self.hub.language, by["EN"])
        return {"log": [f"{e['time']}  {e['text']}" for e in log], "entries": log,
                "entries_da": by["DK"], "entries_en": by["EN"], "entries_de": by["DE"]}


CALENDAR_NAMES = {1: "Kalender blokering", 2: "Kalender stop brugsvand",
                  3: "Kalender sænkning"}


class CalendarSensor(KlimadanNordicModbusBridgeEntity, SensorEntity):
    """One week calendar: today's marked hours ('00-03, 20-23', 'ingen'), the whole
    week in the attributes. Write with the klimadan_nordic_modbus_bridge.set_calendar_day action.

    Which clock the heat pump follows is not known: today is Home Assistant's day."""

    _attr_icon = "mdi:calendar-clock"

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry,
                 calendar: int) -> None:
        super().__init__(hub, hub.settings_co, f"calendar_{calendar}",
                         CALENDAR_NAMES[calendar])
        self._cal = calendar

    def _read(self) -> bool:
        """The bridge sends zeros until it has read the calendars from the board."""
        state = self.hub.state_co.data or {}
        age = ((state.get("raw") or {}).get("age_s") or {}).get("calendar", -1)
        return age is not None and age >= 0

    @property
    def native_value(self) -> str | None:
        if not self._read():
            return None
        mask = self.hub.calendar(self._cal, dt_util.now().weekday())
        if mask is None:
            return None
        return weekcal.format_hours(mask) or "ingen"

    @property
    def extra_state_attributes(self) -> dict[str, Any] | None:
        if not self._read():
            return None
        days = [self.hub.calendar(self._cal, d) for d in range(7)]
        attrs: dict[str, Any] = {"calendar": self._cal,
                                 "description": weekcal.CALENDARS[self._cal]}
        for d, mask in enumerate(days):
            attrs[weekcal.DAYS[d]] = weekcal.format_hours(mask or 0) or "ingen"
        attrs["masks"] = days
        attrs["calendars_in_use"] = self.hub.setting(35) == 1
        return attrs


# (key, name, kind, status): energy.py. Heat is the board's own varmeeffekt; electricity
# is estimated as heat / COP, so it is no meter reading.
ENERGY_SENSORS = [
    ("energy_heat", "Varmeenergi", "heat", None),
    ("energy_heat_varme", "Varmeenergi centralvarme", "heat", "varme"),
    ("energy_heat_brugsvand", "Varmeenergi brugsvand", "heat", "brugsvand"),
    ("energy_el", "Elforbrug (estimeret)", "el", None),
    ("energy_el_varme", "Elforbrug centralvarme (estimeret)", "el", "varme"),
    ("energy_el_brugsvand", "Elforbrug brugsvand (estimeret)", "el", "brugsvand"),
]


class EnergySensor(StateEntity, RestoreSensor):
    """kWh counter, summed at every state poll; survives restarts (RestoreSensor).

    The central-heating and hot-water counters also move the heat the tank gained through
    the heating loop (energy.py TankGain) from the one to the other; the totals do not
    change. Without a tank volume (option 0) nothing is moved."""

    _attr_device_class = SensorDeviceClass.ENERGY
    _attr_state_class = SensorStateClass.TOTAL_INCREASING
    _attr_native_unit_of_measurement = UnitOfEnergy.KILO_WATT_HOUR
    _attr_suggested_display_precision = 2

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry,
                 key: str, name: str, kind: str, status: str | None,
                 tank_liters: float = 0) -> None:
        super().__init__(hub, entry, key, name)
        self._kind = kind
        self._status = status
        self._tank = TankGain(tank_liters) if status in ("varme", "brugsvand") else None
        self._kwh = 0.0
        self._prev: Sample | None = None

    async def async_added_to_hass(self) -> None:
        await super().async_added_to_hass()
        last = await self.async_get_last_sensor_data()
        if last is not None and last.native_value is not None:
            try:
                self._kwh = max(float(last.native_value), 0.0)
            except (TypeError, ValueError):
                self._kwh = 0.0

    def _handle_coordinator_update(self) -> None:
        now = time.monotonic()
        self._kwh += interval_kwh(self._prev, now, self._kind, self._status)
        data = self.coordinator.data or {}
        values = data.get("values") or {}
        if self.coordinator.last_update_success and data:
            raw = data.get("raw") or {}
            mask = raw.get("output_mask")
            age = (raw.get("age_s") or {}).get("outmask")
            # the 3-way valve (output_mask bit 4); unknown while the mask is stale
            valve = bool(mask >> 4 & 1) if isinstance(mask, int) and isinstance(age, int) \
                and age >= 0 else None
            self._prev = Sample(now, values.get("varmeeffekt"), values.get("cop"),
                                (data.get("status") or {}).get("name"), valve=valve,
                                supply=values.get("varme_frem"), top=values.get("vv_top"),
                                middle=values.get("vv_middel"), bottom=values.get("vv_bund"))
            if self._tank:
                moved = shifted_kwh(self._kind, self._status, self._tank.update(self._prev))
                self._kwh = max(self._kwh + moved, 0.0)
        else:
            self._prev = None  # no reading: the next interval starts fresh
            if self._tank:
                self._tank.reset()
        super()._handle_coordinator_update()

    @property
    def native_value(self) -> float:
        return round(self._kwh, 4)


def _entity_state(hass: HomeAssistant, entity_id: str) -> tuple[str | None, str | None]:
    """(state, unit) of another entity; (None, None) if it does not exist."""
    state = hass.states.get(entity_id)
    if state is None:
        return None, None
    return state.state, state.attributes.get("unit_of_measurement")


def read_el_kw(hub: KlimadanNordicModbusBridgeHub, power_entity: str | None) -> float | None:
    """The heat pump's electrical power in kW: the power meter from the options (sign
    ignored, cost.power_kw), else the estimate heat / COP from the bridge."""
    if power_entity:
        return power_kw(*_entity_state(hub.hass, power_entity))
    co = hub.state_co
    if not (co.last_update_success and co.data):
        return None
    values = co.data.get("values") or {}
    return estimated_el_kw(values.get("varmeeffekt"), values.get("cop"))


class ElPowerSensor(StateEntity, SensorEntity):
    """Current electricity use (W): the power meter from the options, its sign
    ignored, or the estimate heat / COP without one. Always present; the cost
    sensors count from the same figure."""

    _attr_device_class = SensorDeviceClass.POWER
    _attr_state_class = SensorStateClass.MEASUREMENT
    _attr_native_unit_of_measurement = UnitOfPower.WATT
    _attr_suggested_display_precision = 0
    _attr_icon = "mdi:flash"

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry,
                 power_entity: str | None) -> None:
        super().__init__(hub, entry, "el_power",
                         "Eleffekt" if power_entity else "Eleffekt (estimeret)")
        self._power_entity = power_entity

    async def async_added_to_hass(self) -> None:
        await super().async_added_to_hass()
        if self._power_entity:
            # follow the meter itself, not the bridge's 10 s poll
            self.async_on_remove(async_track_state_change_event(
                self.hass, [self._power_entity], self._meter_changed))

    @callback
    def _meter_changed(self, _event: Any) -> None:
        self.async_write_ha_state()

    @property
    def available(self) -> bool:
        if self._power_entity:  # needs the meter, not the bridge
            return self.native_value is not None
        return super().available

    @property
    def native_value(self) -> float | None:
        kw = read_el_kw(self.hub, self._power_entity)
        return None if kw is None else round(kw * 1000, 1)

    @property
    def extra_state_attributes(self) -> dict[str, Any]:
        return {"power_entity": self._power_entity,
                "source": "meter" if self._power_entity else "estimate"}


# (key, name, period): cost.py. Electricity from the power entity in the options, or
# the estimate (heat / COP, as energy_el) without one, times the price entity.
COST_SENSORS = [
    ("cost_day", "Elomkostning i dag", "day"),
    ("cost_month", "Elomkostning denne måned", "month"),
    ("cost_year", "Elomkostning i år", "year"),
]


class CostSensor(StateEntity, RestoreSensor):
    """Cost this day/month/year in Home Assistant's currency; starts again from 0 at
    the period's start (last_reset), kept over restarts within the period.

    Sampled on its own timer (STATE_INTERVAL), not on the bridge's updates: with a
    power meter the cost does not depend on the bridge."""

    _attr_device_class = SensorDeviceClass.MONETARY
    _attr_state_class = SensorStateClass.TOTAL  # monetary: total with last_reset
    _attr_suggested_display_precision = 2
    _attr_icon = "mdi:cash"

    def __init__(self, hub: KlimadanNordicModbusBridgeHub, entry: KlimadanNordicModbusBridgeConfigEntry,
                 price_entity: str, power_entity: str | None, key: str, name: str,
                 period: str) -> None:
        super().__init__(hub, entry, key, name if power_entity else f"{name} (estimeret)")
        self._price_entity = price_entity
        self._power_entity = power_entity
        self._period = period
        # the price entity must be in this currency (its unit may say DKK/kWh, kr/MWh)
        self._attr_native_unit_of_measurement = hub.hass.config.currency
        self._cost = 0.0
        self._attr_last_reset = period_start(dt_util.now(), period)
        self._prev: CostSample | None = None

    async def async_added_to_hass(self) -> None:
        await super().async_added_to_hass()
        last_state = await self.async_get_last_state()
        last = await self.async_get_last_sensor_data()
        if last_state is not None and last is not None and last.native_value is not None:
            reset = dt_util.parse_datetime(str(last_state.attributes.get("last_reset", "")))
            # only the same period carries over: after a restart in a new day it is 0
            if reset is not None and reset == self._attr_last_reset:
                try:
                    self._cost = float(last.native_value)
                except (TypeError, ValueError):
                    self._cost = 0.0
        self.async_on_remove(async_track_time_interval(
            self.hass, self._tick, STATE_INTERVAL))
        # roll over at midnight on the dot, not up to one tick late
        self.async_on_remove(async_track_time_change(
            self.hass, self._tick, hour=0, minute=0, second=0))
        self._prev = self._sample(time.monotonic())

    @property
    def available(self) -> bool:
        # with a power meter the cost does not need the bridge at all
        return True if self._power_entity else super().available

    def _roll(self) -> None:
        start = period_start(dt_util.now(), self._period)
        if start != self._attr_last_reset:
            self._attr_last_reset = start
            self._cost = 0.0

    def _read_price(self) -> float | None:
        return price_per_kwh(*_entity_state(self.hass, self._price_entity))

    def _read_el_kw(self) -> float | None:
        return read_el_kw(self.hub, self._power_entity)

    def _sample(self, now: float) -> CostSample:
        return CostSample(now, self._read_el_kw(), self._read_price())

    @callback
    def _tick(self, _now: Any) -> None:
        now = time.monotonic()
        cost = interval_cost(self._prev, now)
        self._roll()
        self._cost += cost
        self._prev = self._sample(now)
        self.async_write_ha_state()

    def _handle_coordinator_update(self) -> None:
        """Counted on the timer; the bridge's updates only refresh availability."""
        self.async_write_ha_state()

    @property
    def native_value(self) -> float:
        return round(self._cost, 4)

    @property
    def extra_state_attributes(self) -> dict[str, Any]:
        el_kw = self._read_el_kw()
        return {
            "price_entity": self._price_entity,
            "price_per_kwh": self._read_price(),
            "power_entity": self._power_entity,
            "source": "meter" if self._power_entity else "estimate",
            "power_w": None if el_kw is None else round(el_kw * 1000, 1),
        }


_LOGGER = logging.getLogger(__name__)

