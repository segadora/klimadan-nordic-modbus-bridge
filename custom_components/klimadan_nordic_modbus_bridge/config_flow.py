"""Config flow for the Klimadan Nordic Modbus Bridge: one entry per bridge.

Two ways in: the user types the address, or zeroconf finds the bridge's
_klimadan-n10c._tcp service (firmware/main/discovery.c). Either way the bridge's MAC
(/api/state "mac", TXT "mac") is the entry's unique id, so a bridge that comes back
on another IP address updates its entry instead of becoming a second one. Bridges on
firmware without "mac" fall back to the host as the id.
"""
from __future__ import annotations

from typing import Any

import voluptuous as vol

from collections.abc import Mapping

from homeassistant.config_entries import ConfigEntry, ConfigFlow, ConfigFlowResult, \
    OptionsFlow
from homeassistant.const import CONF_NAME, CONF_PASSWORD
from homeassistant.core import callback
from homeassistant.data_entry_flow import AbortFlow
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.helpers.device_registry import format_mac
from homeassistant.helpers.selector import EntitySelector, EntitySelectorConfig, \
    NumberSelector, NumberSelectorConfig, NumberSelectorMode, TextSelector, \
    TextSelectorConfig, TextSelectorType

try:
    from homeassistant.helpers.service_info.zeroconf import ZeroconfServiceInfo
except ImportError:  # Home Assistant before 2025.1
    from homeassistant.components.zeroconf import ZeroconfServiceInfo

from .api import BridgeApi, BridgeApiError, BridgeAuthError
from .const import CONF_HOST, CONF_LANGUAGE, CONF_POWER_ENTITY, CONF_PRICE_ENTITY, \
    CONF_TANK_LITERS, DEFAULT_NAME, DEFAULT_TANK_LITERS, DOMAIN, LANGUAGES


_PASSWORD = TextSelector(TextSelectorConfig(type=TextSelectorType.PASSWORD))
_PRICE_ENTITY = EntitySelector(
    EntitySelectorConfig(domain=["sensor", "input_number", "number"]))
_POWER_ENTITY = EntitySelector(EntitySelectorConfig(domain="sensor", device_class="power"))
_TANK_LITERS = NumberSelector(NumberSelectorConfig(
    min=0, max=1000, step=1, unit_of_measurement="L", mode=NumberSelectorMode.BOX))


def _schema(name: str = DEFAULT_NAME) -> dict:
    return {
        vol.Required(CONF_NAME, default=name): str,
        vol.Required(CONF_LANGUAGE, default="DK"): vol.In(LANGUAGES),
        vol.Optional(CONF_PASSWORD): _PASSWORD,
    }


async def _check_password(api: BridgeApi) -> str | None:
    """None if the password fits (or the bridge has none), else the form error."""
    try:
        if await api.password_set():
            await api.check_password()
    except BridgeAuthError:
        return "invalid_auth"
    except BridgeApiError:
        return "cannot_connect"
    return None


class KlimadanNordicModbusBridgeConfigFlow(ConfigFlow, domain=DOMAIN):
    VERSION = 1

    def __init__(self) -> None:
        self._host: str | None = None

    @staticmethod
    @callback
    def async_get_options_flow(config_entry: ConfigEntry) -> OptionsFlow:
        return KlimadanNordicModbusBridgeOptionsFlow()

    async def _claim(self, host: str, mac: str | None) -> None:
        """Set the unique id (MAC, else host); abort if the bridge is configured,
        moving its entry to this host when the address changed."""
        for entry in self._async_current_entries(include_ignore=False):
            if entry.data.get(CONF_HOST) == host:  # e.g. an entry from before the MAC id
                raise AbortFlow("already_configured")
        await self.async_set_unique_id(format_mac(mac) if mac else host)
        self._abort_if_unique_id_configured(updates={CONF_HOST: host})

    def _create(self, user_input: dict[str, Any]) -> ConfigFlowResult:
        return self.async_create_entry(
            title=user_input[CONF_NAME],
            data={CONF_HOST: self._host, CONF_NAME: user_input[CONF_NAME],
                  CONF_LANGUAGE: user_input[CONF_LANGUAGE],
                  CONF_PASSWORD: user_input.get(CONF_PASSWORD) or ""},
        )

    async def async_step_user(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        errors: dict[str, str] = {}
        if user_input is not None:
            host = user_input[CONF_HOST].strip().removesuffix("/")
            if not host:
                errors[CONF_HOST] = "invalid_host"
            else:
                api = BridgeApi(host, async_get_clientsession(self.hass),
                                user_input.get(CONF_PASSWORD))
                try:
                    state = await api.state()
                except BridgeApiError:
                    errors[CONF_HOST] = "cannot_connect"
                else:
                    await self._claim(host, state.get("mac") or None)
                    self._host = host
                    if err := await _check_password(api):
                        errors["base" if err == "cannot_connect" else CONF_PASSWORD] = err
                    else:
                        return self._create(user_input)

        schema = vol.Schema({vol.Required(CONF_HOST): str, **_schema()})
        return self.async_show_form(
            step_id="user", data_schema=self.add_suggested_values_to_schema(schema, user_input),
            errors=errors,
        )

    async def async_step_zeroconf(
        self, discovery_info: ZeroconfServiceInfo
    ) -> ConfigFlowResult:
        """A bridge announced itself (_klimadan-n10c._tcp, TXT mac/board/fw)."""
        host = str(discovery_info.ip_address)
        mac = (discovery_info.properties or {}).get("mac") or None
        await self._claim(host, mac)
        self._host = host
        board = (discovery_info.properties or {}).get("board") or "?"
        self.context["title_placeholders"] = {"host": host, "board": board}
        return await self.async_step_discovery_confirm()

    async def async_step_discovery_confirm(
        self, user_input: dict[str, Any] | None = None
    ) -> ConfigFlowResult:
        errors: dict[str, str] = {}
        if user_input is not None:
            api = BridgeApi(self._host, async_get_clientsession(self.hass),
                            user_input.get(CONF_PASSWORD))
            if err := await _check_password(api):
                errors["base" if err == "cannot_connect" else CONF_PASSWORD] = err
            else:
                return self._create(user_input)
        return self.async_show_form(
            step_id="discovery_confirm",
            data_schema=self.add_suggested_values_to_schema(vol.Schema(_schema()), user_input),
            description_placeholders=self.context.get("title_placeholders", {}),
            errors=errors,
        )

    async def async_step_reauth(self, entry_data: Mapping[str, Any]) -> ConfigFlowResult:
        """A control request got HTTP 401: the bridge's password changed."""
        return await self.async_step_reauth_confirm()

    async def async_step_reauth_confirm(
        self, user_input: dict[str, Any] | None = None
    ) -> ConfigFlowResult:
        entry = self.hass.config_entries.async_get_entry(self.context["entry_id"])
        assert entry is not None
        errors: dict[str, str] = {}
        if user_input is not None:
            password = user_input.get(CONF_PASSWORD) or ""
            api = BridgeApi(entry.data[CONF_HOST], async_get_clientsession(self.hass), password)
            if err := await _check_password(api):
                errors["base" if err == "cannot_connect" else CONF_PASSWORD] = err
            else:
                self.hass.config_entries.async_update_entry(
                    entry, data={**entry.data, CONF_PASSWORD: password}
                )
                await self.hass.config_entries.async_reload(entry.entry_id)
                return self.async_abort(reason="reauth_successful")
        return self.async_show_form(
            step_id="reauth_confirm",
            data_schema=vol.Schema({vol.Optional(CONF_PASSWORD): _PASSWORD}),
            description_placeholders={"host": entry.data[CONF_HOST]},
            errors=errors,
        )


class KlimadanNordicModbusBridgeOptionsFlow(OptionsFlow):
    """Optional extras that need no bridge: the electricity price for the cost sensors,
    and a power meter on the heat pump for the electricity behind that cost.

    No price: the cost sensors are not created. No power entity: the cost uses the
    estimate (heat / COP). Saving reloads the entry (__init__.py).
    """

    async def async_step_init(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        if user_input is not None:
            options = {**self.config_entry.options}
            for key in (CONF_PRICE_ENTITY, CONF_POWER_ENTITY):
                options.pop(key, None)
                if user_input.get(key):
                    options[key] = user_input[key]
            options.pop(CONF_TANK_LITERS, None)
            if user_input.get(CONF_TANK_LITERS) is not None:  # 0 is a value: off
                options[CONF_TANK_LITERS] = int(user_input[CONF_TANK_LITERS])
            return self.async_create_entry(data=options)
        # suggested, not default: a default would come back when the field is cleared
        schema = vol.Schema({
            vol.Optional(CONF_PRICE_ENTITY): _PRICE_ENTITY,
            vol.Optional(CONF_POWER_ENTITY): _POWER_ENTITY,
            vol.Optional(CONF_TANK_LITERS): _TANK_LITERS,
        })
        suggested = {CONF_TANK_LITERS: DEFAULT_TANK_LITERS, **self.config_entry.options}
        return self.async_show_form(
            step_id="init",
            data_schema=self.add_suggested_values_to_schema(schema, suggested),
        )
