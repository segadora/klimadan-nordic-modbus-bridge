"""Constants for the Klimadan Nordic Modbus Bridge integration (firmware/API.md)."""
from datetime import timedelta

DOMAIN = "klimadan_nordic_modbus_bridge"

CONF_LANGUAGE = "language"
CONF_HOST = "host"
# options: entity holding the current electricity price (optional; cost sensors)
CONF_PRICE_ENTITY = "price_entity"
# options: measured electrical power of the heat pump (W/kW, optional); the cost
# uses it instead of the heat / COP estimate
CONF_POWER_ENTITY = "power_entity"
# options: volume of the hot water tank in litres. The tank also heats through the
# heating loop while the board is in varme (energy.py TankGain); that heat is counted as
# hot water. 0 switches the correction off.
CONF_TANK_LITERS = "tank_liters"
DEFAULT_TANK_LITERS = 165
DEFAULT_NAME = "Varmepumpe"
LANGUAGES = ["DK", "EN", "DE"]

STATE_INTERVAL = timedelta(seconds=10)
SETTINGS_INTERVAL = timedelta(minutes=5)
ALARM_LOG_INTERVAL = timedelta(minutes=2)
JOB_POLL_INTERVAL = 0.7
# s: the readings (temperatures, pump speeds) count as old when the bridge has not seen
# them for this long. The display polls its 13 requests round robin every ~1.5 s
# (klimadan-firmware rs485_protocol.md), so they normally are a few seconds old.
STALE_AFTER_S = 60
CONFIRM_TIMEOUT = 60  # s: one write can sit behind queued jobs for tens of seconds
