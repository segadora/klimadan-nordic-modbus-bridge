"""Klimadan heat pump through the RS485 bridge (firmware/API.md).

Three coordinators read the bridge's JSON endpoints; every change is a job that the
bridge performs quietly after the display's ACK, so the display stays master and the
integration never talks to the bus directly.
"""
from __future__ import annotations

import asyncio
import hashlib
import logging
from pathlib import Path
from typing import Any

import voluptuous as vol
from homeassistant.components.frontend import add_extra_js_url
from homeassistant.components.http import StaticPathConfig
from homeassistant.config_entries import ConfigEntry, ConfigEntryState
from homeassistant.const import CONF_NAME, CONF_PASSWORD, Platform
from homeassistant.core import HomeAssistant, ServiceCall
from homeassistant.exceptions import ConfigEntryNotReady, HomeAssistantError, \
    ServiceValidationError
from homeassistant.helpers import config_validation as cv
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.helpers.device_registry import CONNECTION_NETWORK_MAC, DeviceInfo
from homeassistant.helpers.update_coordinator import DataUpdateCoordinator

from . import weekcal
from .api import BridgeApi, BridgeApiError, BridgeAuthError
from .const import ALARM_LOG_INTERVAL, CONFIRM_TIMEOUT, DEFAULT_NAME, DOMAIN, \
    JOB_POLL_INTERVAL, SETTINGS_INTERVAL, STATE_INTERVAL

_LOGGER = logging.getLogger(__name__)

PLATFORMS = [
    Platform.BINARY_SENSOR,
    Platform.BUTTON,
    Platform.NUMBER,
    Platform.SELECT,
    Platform.SENSOR,
    Platform.SWITCH,
]

type KlimadanNordicModbusBridgeConfigEntry = ConfigEntry[KlimadanNordicModbusBridgeHub]


class KlimadanNordicModbusBridgeHub:
    """Reads /api/state, /api/settings and /api/alarmlog; writes through jobs."""

    def __init__(self, hass: HomeAssistant, entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
        self.hass = hass
        self.entry = entry
        self.host: str = entry.data["host"]
        self.language: str = entry.data["language"]
        # the options this hub was set up with (an options change reloads the entry)
        self.options: dict[str, Any] = dict(entry.options)
        self.api = BridgeApi(self.host, async_get_clientsession(hass),
                             entry.data.get(CONF_PASSWORD))
        self.data: dict[str, Any] = {}
        self._jobs: dict[int, asyncio.Future[dict[str, Any]]] = {}
        # The entry's unique id is the bridge's MAC (config_flow.py), or the host for
        # entries made before the bridge reported one. Entities and the device hang on
        # it, so a new IP address (updated by discovery) keeps them.
        self.unique_id = entry.unique_id or self.host
        is_mac = ":" in self.unique_id and len(self.unique_id) == 17

        self.device_info = DeviceInfo(
            identifiers={(DOMAIN, self.unique_id)},
            connections={(CONNECTION_NETWORK_MAC, self.unique_id)} if is_mac else set(),
            name=entry.data.get(CONF_NAME, DEFAULT_NAME),
            manufacturer="Klimadan",
            model="Nordic 10C (RS485 bridge)",
            serial_number=self.unique_id,
            configuration_url=f"http://{self.host}/",
        )

    async def async_start(self) -> None:
        """State first (a failed settings fetch is retried independently later)."""
        self.state_co = DataUpdateCoordinator(
            self.hass, _LOGGER,
            name=f"{DOMAIN}_state",
            update_method=self.api.state,
            update_interval=STATE_INTERVAL,
        )
        self.settings_co = DataUpdateCoordinator(
            self.hass, _LOGGER,
            name=f"{DOMAIN}_settings",
            update_method=self.api.settings,
            update_interval=SETTINGS_INTERVAL,
        )
        self.alarmlog_co = DataUpdateCoordinator(
            self.hass, _LOGGER,
            name=f"{DOMAIN}_alarmlog",
            update_method=self.api.alarmlog,
            update_interval=ALARM_LOG_INTERVAL,
        )
        await self.state_co.async_config_entry_first_refresh()
        # Wait for the settings once: every number/switch/select reads it; without it
        # the entities would come up as unavailable and silently wake up in minutes.
        try:
            await self._fetch_once(self.settings_co)
            await self._fetch_once(self.alarmlog_co)
        except BridgeApiError as err:
            raise ConfigEntryNotReady(str(err)) from err

    async def _fetch_once(self, coordinator: DataUpdateCoordinator) -> None:
        result = await coordinator.async_refresh()
        if result is False:
            raise BridgeApiError(coordinator.last_exception or "no data")

    async def async_poll_jobs(self) -> None:
        """Track the job feed so queued writes report back as soon as they finish."""
        result = await self.api.jobs()
        for job in result.get("jobs", []):
            future = self._jobs.get(int(job["id"]))
            if future is not None and not future.done():
                future.set_result(job)

    # ---- reads -------------------------------------------------------------

    @property
    def values(self) -> dict[str, Any]:
        return self.state_co.data.get("values", {}) if self.state_co.data else {}

    @property
    def alarms(self) -> dict[str, Any]:
        return self.state_co.data.get("alarms", {}) if self.state_co.data else {}

    def setting(self, idx: int) -> int | None:
        settings = self.settings_co.data or {}
        rows = settings.get("settings") or []
        row = rows[idx] if idx < len(rows) else None
        return None if row is None else row.get("v")

    # ---- writes ------------------------------------------------------------

    async def async_submit(self, path: str, body: dict[str, Any]) -> dict[str, Any]:
        """POST a control frame; returns the reply or raises the CLI error token."""
        try:
            reply = await self.api.post(path, body)
        except BridgeAuthError as err:
            # the bridge got a password (or another one) since setup: ask for it
            self.entry.async_start_reauth(self.hass)
            raise HomeAssistantError(
                translation_domain=DOMAIN, translation_key="auth_failed"
            ) from err
        if not reply.get("ok"):
            raise HomeAssistantError(
                translation_domain=DOMAIN,
                translation_key="bridge_rejected",
                translation_placeholders={"error": str(reply.get("err", "unknown"))},
            )
        return reply

    async def wait_job(self, job_id: int) -> dict[str, Any]:
        """Wait for the job's own result (the bridge keeps up to 16 in its feed)."""
        future: asyncio.Future[dict[str, Any]] = asyncio.get_running_loop().create_future()
        self._jobs[job_id] = future
        try:
            async with asyncio.timeout(CONFIRM_TIMEOUT):
                while not future.done():
                    await self.async_poll_jobs()
                    if future.done():
                        break
                    await asyncio.sleep(JOB_POLL_INTERVAL)
                return future.result()
        except TimeoutError as err:
            raise HomeAssistantError(
                translation_domain=DOMAIN,
                translation_key="setting_not_confirmed",
                translation_placeholders={"timeout": str(CONFIRM_TIMEOUT)},
            ) from err
        finally:
            self._jobs.pop(job_id, None)

    async def async_set_setting(self, idx: int, value: int) -> None:
        reply = await self.async_submit("/api/setting", {"i": idx, "v": value})
        result = await self.wait_job(int(reply["id"]))
        await self.settings_co.async_request_refresh()
        if result.get("res") != "ok":
            raise HomeAssistantError(
                translation_domain=DOMAIN,
                translation_key="setting_rejected",
                translation_placeholders={
                    "setting": str(idx), "res": str(result.get("res"))},
            )

    async def async_set_relay(self, name: str, on: bool) -> None:
        await self.async_submit("/api/relay", {name: on})
        # the bridge state (relays.sg1/sg2) is in /api/state; refresh it soon
        await self.state_co.async_request_refresh()

    async def async_set_mode(self, mode: str) -> None:
        """Bypass <-> bridge ('Bromode' switch). The firmware makes both safe:
        to bridge the relays close in a quiet window, back to bypass they wait
        out the 'G' 18 quiet time before opening (kl_bus.c apply_mode)."""
        await self.async_submit("/api/mode", {"mode": mode})
        await self.state_co.async_request_refresh()

    async def async_set_relays(self, sg1: bool, sg2: bool) -> None:
        """Both SG relays in one request, so no mode in between is seen by the pump
        for longer than the bridge takes to set the second relay (web.c h_relay)."""
        await self.async_submit("/api/relay", {"sg1": sg1, "sg2": sg2})
        await self.state_co.async_request_refresh()

    async def async_reset_alarms(self) -> None:
        await self.async_submit("/api/alarms/reset", {"all": True})
        await self.state_co.async_request_refresh()

    async def async_fetch_alarmlog(self) -> None:
        reply = await self.async_submit("/api/alarmlog/fetch", {"clear": False})
        # the read itself takes up to 10 quiet windows; a lost frame misses the read
        try:
            await self.wait_job(int(reply["id"]))
        except HomeAssistantError:
            pass  # wait_job's timeout: show what the bridge has
        await self.alarmlog_co.async_request_refresh()

    async def async_clear_alarmlog(self) -> None:
        """'L' 03, then read the log again: the bridge does not re-read it by itself,
        so the cleared log shows at once instead of the old entries."""
        reply = await self.async_submit("/api/alarmlog/fetch", {"clear": True})
        try:
            await self.wait_job(int(reply["id"]))
        except HomeAssistantError:
            pass  # one try only (kl_bus.c): a lost frame leaves the log as it was
        await self.async_fetch_alarmlog()

    async def async_refresh_settings(self) -> None:
        """Re-read every setting from the board (~2 min, one per quiet window)."""
        await self.async_submit("/api/refresh", {})

    def calendar(self, calendar: int, day: int) -> int | None:
        """Hour mask of one calendar day as last read from the board."""
        masks = (self.settings_co.data or {}).get("calendar") or []
        n = weekcal.index(calendar, day)
        return int(masks[n]) if n < len(masks) else None

    async def async_set_calendar(self, calendar: int, day: int, mask: int) -> None:
        """One day: the bridge writes it ('D' 65) and reads it back ('D' 64)."""
        reply = await self.async_submit(
            "/api/calendar", {"cal": calendar, "day": day, "mask": mask})
        result = await self.wait_job(int(reply["id"]))
        await self.settings_co.async_request_refresh()
        if result.get("res") != "ok":
            raise HomeAssistantError(
                translation_domain=DOMAIN,
                translation_key="calendar_rejected",
                translation_placeholders={
                    "calendar": str(calendar), "day": weekcal.DAYS[day],
                    "res": str(result.get("res"))},
            )

    async def async_refresh_calendars(self) -> None:
        """Re-read the three calendars from the board (21 quiet windows, ~3 s)."""
        reply = await self.async_submit("/api/calendar/refresh", {})
        await self.wait_job(int(reply["id"]))
        await self.settings_co.async_request_refresh()


SERVICE_SET_CALENDAR_DAY = "set_calendar_day"
SET_CALENDAR_DAY_SCHEMA = vol.Schema({
    vol.Optional("config_entry_id"): cv.string,
    vol.Required("calendar"): vol.All(vol.Coerce(int), vol.Range(min=1, max=3)),
    vol.Required("day"): vol.In(weekcal.DAYS),
    vol.Optional("hours", default=""): cv.string,
})


def _hub_for(hass: HomeAssistant, entry_id: str | None) -> KlimadanNordicModbusBridgeHub:
    entries = [e for e in hass.config_entries.async_entries(DOMAIN)
               if e.state is ConfigEntryState.LOADED
               and (entry_id is None or e.entry_id == entry_id)]
    if len(entries) != 1:
        raise ServiceValidationError(
            translation_domain=DOMAIN, translation_key="which_bridge")
    return entries[0].runtime_data


async def _set_calendar_day(call: ServiceCall) -> None:
    hub = _hub_for(call.hass, call.data.get("config_entry_id"))
    try:
        mask = weekcal.parse_hours(call.data["hours"])
    except ValueError as err:
        raise ServiceValidationError(
            translation_domain=DOMAIN, translation_key="bad_hours",
            translation_placeholders={"hours": call.data["hours"]}) from err
    await hub.async_set_calendar(
        call.data["calendar"], weekcal.DAYS.index(call.data["day"]), mask)


CONFIG_SCHEMA = cv.config_entry_only_config_schema(DOMAIN)
CARD_URL = f"/{DOMAIN}/klimadan-n10c-card.js"


def _card_hash(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()[:12]


async def async_setup(hass: HomeAssistant, config: dict[str, Any]) -> bool:
    """Serve the Lovelace card (frontend/) and load it on every dashboard."""
    card = Path(__file__).parent / "frontend" / "klimadan-n10c-card.js"
    await hass.http.async_register_static_paths([StaticPathConfig(CARD_URL, str(card), True)])
    # The file is served with a month's browser cache, so the URL carries a hash of its
    # contents: every change (a release or a git pull) is a new URL. The version alone
    # stays the same between releases and kept old cards in the browser.
    digest = await hass.async_add_executor_job(_card_hash, card)
    add_extra_js_url(hass, f"{CARD_URL}?v={digest}")
    return True


async def async_setup_entry(hass: HomeAssistant, entry: KlimadanNordicModbusBridgeConfigEntry) -> bool:
    hub = KlimadanNordicModbusBridgeHub(hass, entry)
    entry.runtime_data = hub
    await hub.async_start()
    await hass.config_entries.async_forward_entry_setups(entry, PLATFORMS)
    entry.async_on_unload(entry.add_update_listener(_async_options_updated))
    if not hass.services.has_service(DOMAIN, SERVICE_SET_CALENDAR_DAY):
        hass.services.async_register(
            DOMAIN, SERVICE_SET_CALENDAR_DAY, _set_calendar_day,
            schema=SET_CALENDAR_DAY_SCHEMA)
    return True


async def _async_options_updated(hass: HomeAssistant,
                                 entry: KlimadanNordicModbusBridgeConfigEntry) -> None:
    """Options saved (price entity): reload so the cost sensors come or go. Data
    updates (reauth, a new host) reload on their own and are skipped here."""
    if dict(entry.options) != entry.runtime_data.options:
        await hass.config_entries.async_reload(entry.entry_id)


async def async_unload_entry(hass: HomeAssistant, entry: KlimadanNordicModbusBridgeConfigEntry) -> bool:
    return await hass.config_entries.async_unload_platforms(entry, PLATFORMS)
