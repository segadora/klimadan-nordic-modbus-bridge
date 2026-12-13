"""HTTP client for the bridge (firmware/API.md): plain REST.

Reads are open. With a password set on the bridge, every POST carries it in the
X-Password header (percent-encoded); a wrong or missing one answers HTTP 401.
"""
from __future__ import annotations

from typing import Any
from urllib.parse import quote

import aiohttp


class BridgeApiError(Exception):
    """The bridge is not reachable (coordinator retries with backoff)."""


class BridgeAuthError(BridgeApiError):
    """The bridge has a password and refused ours (HTTP 401)."""


class BridgeApi:
    def __init__(
        self, host: str, session: aiohttp.ClientSession, password: str | None = None
    ) -> None:
        self.host = host
        self._base = f"http://{host}"
        self._session = session
        self._password = password or None

    async def _json(self, method: str, path: str, body: dict[str, Any] | None = None) -> Any:
        try:
            headers = {}
            if method == "POST" and self._password:
                headers["X-Password"] = quote(self._password, safe="")
            async with self._session.request(
                method, self._base + path, json=body, headers=headers,
                timeout=aiohttp.ClientTimeout(total=10),
            ) as resp:
                if resp.status == 401:
                    raise BridgeAuthError(f"{path}: wrong or missing password")
                if resp.status != 200:
                    raise BridgeApiError(f"{path}: HTTP {resp.status}")
                data = await resp.json(content_type=None)
                return data if isinstance(data, dict) else {}
        except (TimeoutError, aiohttp.ClientError) as err:
            raise BridgeApiError(str(err)) from err

    async def state(self) -> Any:
        return await self._json("GET", "/api/state")

    async def settings(self) -> Any:
        return await self._json("GET", "/api/settings")

    async def alarmlog(self) -> Any:
        return await self._json("GET", "/api/alarmlog")

    async def jobs(self) -> Any:
        return await self._json("GET", "/api/jobs")

    async def password_set(self) -> bool:
        """True if the bridge has a password (firmware without /api/auth: False)."""
        try:
            return bool((await self._json("GET", "/api/auth")).get("password"))
        except BridgeAuthError:
            raise
        except BridgeApiError as err:
            if "HTTP 404" in str(err):
                return False
            raise

    async def check_password(self) -> None:
        """Raises BridgeAuthError if the bridge refuses our password."""
        await self._json("POST", "/api/auth", {})

    async def post(self, path: str, body: dict[str, Any]) -> Any:
        """One control frame; returns {"ok": true, "id": N} or the error token."""
        return await self._json("POST", path, body)
