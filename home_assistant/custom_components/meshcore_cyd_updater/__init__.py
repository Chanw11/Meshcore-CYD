"""Install published MeshCore CYD firmware through the local Supervisor ingress."""

import asyncio
import logging
import os
import re
from types import SimpleNamespace

from yarl import URL

import aiohttp
from awesomeversion import AwesomeVersion
try:
    import probatio as vol
except ImportError:
    import voluptuous as vol

try:
    from homeassistant.components.hassio.handler import get_supervisor_connection
except ImportError:
    # Older HA OS versions use a Supervisor token rather than the Core socket.
    def get_supervisor_connection(hass):
        host = os.environ.get("SUPERVISOR")
        token = os.environ.get("SUPERVISOR_TOKEN")
        if not host or not token:
            raise UpdateError("The installer needs the Supervisor connection from Home Assistant OS.")
        return SimpleNamespace(
            session=async_get_clientsession(hass),
            base_url=URL(f"http://{host}"),
            auth_headers={"Authorization": f"Bearer {token}"},
        )
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.helpers.service import async_register_admin_service
from homeassistant.helpers import config_validation as cv
from homeassistant.exceptions import HomeAssistantError

from .builder import Builder, PROJECT, TAG, UpdateError

DOMAIN = "meshcore_cyd_updater"
_LOGGER = logging.getLogger(__name__)
CONFIG_SCHEMA = vol.Schema({
    DOMAIN: vol.Schema({
        vol.Optional("addon_slug", default="5c53de3b_esphome"): vol.Match(r"^[a-z0-9_-]+\Z"),
        vol.Optional("configuration", default="meshcore-cyd.yaml"): vol.Match(r"^[a-zA-Z0-9_-]+[.]yaml\Z"),
        vol.Optional("version_entity", default="sensor.meshcore_cyd_firmware_version"): cv.entity_id,
    }),
}, extra=vol.ALLOW_EXTRA)


async def _supervisor_json(connection, method, path, **kwargs):
    async with connection.session.request(
        method, connection.base_url.with_path(path), headers=connection.auth_headers,
        allow_redirects=False, timeout=aiohttp.ClientTimeout(total=15), **kwargs
    ) as reply:
        reply.raise_for_status()
        payload = await reply.json()
    if not isinstance(payload, dict) or payload.get("result") != "ok" or not isinstance(payload.get("data"), dict):
        raise UpdateError("Supervisor did not confirm the Device Builder request.")
    return payload["data"]


async def _install(hass, cfg, user_id, tag, installed):
    web = async_get_clientsession(hass)
    async with web.get(
        f"https://api.github.com/repos/{PROJECT}/releases/tags/{tag}",
        headers={"Accept": "application/vnd.github+json"}, allow_redirects=False,
        timeout=aiohttp.ClientTimeout(total=15)
    ) as reply:
        if reply.status != 200:
            raise UpdateError("The selected release could not be verified on GitHub.")
        release = await reply.json()
    if not isinstance(release, dict) or release.get("draft") is not False or release.get("tag_name") != tag:
        raise UpdateError("GitHub did not confirm this published MeshCore CYD release.")

    connection = get_supervisor_connection(hass)
    app = await _supervisor_json(connection, "GET", f"/addons/{cfg['addon_slug']}/info")
    ingress = re.fullmatch(r"/api/hassio_ingress/([A-Za-z0-9_-]+)/?", app.get("ingress_url") or "")
    if not ingress:
        raise UpdateError("Device Builder must be running as a Home Assistant app with ingress enabled.")
    session = await _supervisor_json(connection, "POST", "/ingress/session", json={"user_id": user_id})
    cookie = session.get("session", "")
    if not re.fullmatch(r"[A-Za-z0-9_-]+", cookie):
        raise UpdateError("Supervisor did not create an ingress session.")
    url = connection.base_url.with_path(f"/ingress/{ingress[1]}/ws")
    async with connection.session.ws_connect(
        url,
        headers={
            "Cookie": f"ingress_session={cookie}",
            "X-Hass-Source": "core.ingress",
            "X-Ingress-Path": f"/api/hassio_ingress/{ingress[1]}",
            "X-Forwarded-Prefix": f"/api/hassio_ingress/{ingress[1]}",
        },
        heartbeat=30,
        timeout=aiohttp.ClientWSTimeout(ws_close=10),
    ) as socket:
        async with asyncio.timeout(15):
            hello = await socket.receive_json()
        if hello.get("ha_ingress") is not True or hello.get("requires_auth") is not False:
            raise UpdateError("Device Builder did not accept Supervisor ingress authentication.")
        builder = Builder(socket)
        compile_id = await builder.queue_install(cfg["configuration"], tag)
        await builder.confirm_install(cfg["configuration"], compile_id, installed, tag[1:])


async def async_setup(hass, config):
    """Register an install action for the configured CYD."""
    cfg = config[DOMAIN]
    lock = asyncio.Lock()

    def installed():
        state = hass.states.get(cfg["version_entity"])
        return state.state if state else "unknown"

    async def install(call):
        user_id = call.context.user_id
        user = await hass.auth.async_get_user(user_id) if user_id else None
        if user is None or not user.is_active or not user.is_admin:
            raise HomeAssistantError("Start this update from an administrator account in Home Assistant.")
        tag = call.data["release"]
        current = installed()
        if not TAG.fullmatch(tag) or not TAG.fullmatch(f"v{current}"):
            raise HomeAssistantError("The CYD must be online and reporting its firmware release.")
        if AwesomeVersion(tag[1:]) <= AwesomeVersion(current):
            raise HomeAssistantError("Select a published version newer than the installed firmware.")
        if lock.locked():
            raise HomeAssistantError("A MeshCore CYD update is already running.")
        async with lock:
            try:
                await _install(hass, cfg, user_id, tag, installed)
            except UpdateError as exc:
                raise HomeAssistantError(str(exc)) from None
            except (TimeoutError, aiohttp.ClientError, ValueError, KeyError, TypeError, AttributeError) as exc:
                _LOGGER.debug("CYD update interrupted (%s)", type(exc).__name__)
                raise HomeAssistantError(
                    "Could not confirm the update. Check Device Builder's job queue before retrying."
                ) from None

    async_register_admin_service(
        hass, DOMAIN, "install", install, vol.Schema({vol.Required("release"): cv.string})
    )
    return True
