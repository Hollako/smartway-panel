"""Deliver locally staged, signed SmartWay firmware to the panel."""
from dataclasses import dataclass
import json
from ipaddress import IPv4Address
from pathlib import Path
import re
import secrets
from time import monotonic

from aiohttp import web
import voluptuous as vol

from homeassistant.components import mqtt, websocket_api
from homeassistant.components.http import HomeAssistantView
from homeassistant.core import callback
from homeassistant.exceptions import HomeAssistantError

from .firmware_cache import CACHE_KEY, INVALID, RELEASE_DIR, read_release
from .panels import PANEL_FIELD, PANEL_VALUE, selected_panel

DATA_KEY = "smartway_esp32_panel_download"
ACTIVE_PHASES = {"requested", "downloading", "rebooting", "verifying"}


class FirmwareStatus:
    def __init__(self):
        self.last_seen = None
        self.installed = None
        self.photo_id = None
        self.home_photo_id = None
        self.cached_photos = None
        self.layout_revision = None
        self.phase = "idle"
        self.target = None
        self.percent = None
        self.deadline = 0
        self.error = None
        self.reset_reason = None
        self.network = {}
        self.ha_receiving = None

    @property
    def online(self):
        return self.last_seen is not None and monotonic() - self.last_seen < 18

    @property
    def busy(self):
        if self.phase in ACTIVE_PHASES and monotonic() >= self.deadline:
            self.phase = "unconfirmed"
        return self.phase in ACTIVE_PHASES

    def requested(self, sequence):
        self.target = sequence
        self.percent = None
        self.error = None
        self.reset_reason = None
        self.phase = "requested"
        self.deadline = monotonic() + (45 if self.installed is not None else 300)

    @callback
    def availability(self, message):
        if not message.retain and message.payload == "offline":
            self.last_seen = None

    def booted(self, data):
        reason = data.get("reset_reason")
        if type(reason) is int:
            self.reset_reason = reason
        self._report_version(data)

    @callback
    def telemetry(self, message):
        if message.retain:
            return
        try:
            data = json.loads(message.payload)
        except (TypeError, ValueError):
            return
        if not isinstance(data, dict) or type(data.get("on")) is not bool:
            return
        self.last_seen = monotonic()
        self.ha_receiving = data["ha_receiving"] if type(data.get("ha_receiving")) is bool else None
        network = {}
        for field in ("ethernet_ip", "wifi_ip", "mqtt_ip"):
            value = data.get(field)
            if isinstance(value, str) and 0 < len(value) <= 15:
                try:
                    network[field] = str(IPv4Address(value))
                except ValueError:
                    pass
        if network.get("mqtt_ip"):
            for interface in ("ethernet", "wifi"):
                if network["mqtt_ip"] == network.get(f"{interface}_ip"):
                    network["active"] = interface
                    break
        self.network = network
        photo_id = data.get("photo")
        self.photo_id = photo_id if isinstance(photo_id, str) and len(photo_id) <= 24 else None
        home_photo = data.get("home_photo")
        self.home_photo_id = home_photo if isinstance(home_photo, str) and len(home_photo) <= 24 else None
        cached = data.get("cached_photos")
        self.cached_photos = ({value for value in cached.split(",") if re.fullmatch("[0-9a-f]{24}", value)}
                              if isinstance(cached, str) and len(cached) <= 199 else None)
        revision = data.get("layout_revision")
        self.layout_revision = revision if isinstance(revision, str) and re.fullmatch("[a-f0-9]{16}", revision) else None
        self._report_version(data)

    def _report_version(self, data):
        version = data.get("firmware")
        if type(version) is not int or version < 1:
            return
        self.installed = version
        if self.target is None:
            return
        if version == self.target:
            if data.get("confirmed") is True:
                self.phase = "success"
                self.percent = 100
            elif self.phase != "verifying":
                self.phase = "verifying"
                self.deadline = monotonic() + 115
            return
        phase = data.get("ota_phase")
        if data.get("ota_target") != self.target or phase not in ("downloading", "rebooting", "failed"):
            if self.phase in ("rebooting", "verifying", "success") or (
                self.phase == "unconfirmed" and self.percent == 100
            ):
                self.phase = "rolled_back"
            return
        if self.phase in ("failed", "rolled_back", "success", "unconfirmed"):
            return
        if self.phase in ("rebooting", "verifying") and phase == "downloading":
            return
        percent = data.get("ota_percent")
        if type(percent) is int and 0 <= percent <= 100:
            self.percent = percent
        if phase == "rebooting":
            if self.phase != "rebooting":
                self.deadline = monotonic() + 115
        elif phase == "downloading":
            self.deadline = monotonic() + 45
        else:
            error = data.get("ota_error")
            self.error = error if isinstance(error, str) and re.fullmatch(r"[A-Z0-9_ ]{1,40}", error) else None
        self.phase = phase


@websocket_api.websocket_command({
    vol.Required("type"): "smartway_esp32_panel/update_status",
    vol.Optional("check"): bool,
    PANEL_FIELD: PANEL_VALUE,
})
@websocket_api.require_admin
@websocket_api.async_response
async def update_status(hass, connection, message):
    panel = selected_panel(hass, connection, message)
    if panel is None:
        return
    cache = hass.data[CACHE_KEY]
    if message.get("check"):
        hass.async_create_background_task(cache.check(), "SmartWay manual firmware check")
    release = cache.available
    status = panel.firmware
    busy = status.busy
    connection.send_result(message["id"], {
        "check_phase": cache.phase, "check_error": cache.error, "checked": cache.checked,
        "available": release, "installed": status.installed, "online": status.online,
        "phase": status.phase, "percent": status.percent, "target": status.target,
        "error": status.error, "reset_reason": status.reset_reason,
        "layout_revision": status.layout_revision if status.online else None,
        "can_update": not cache.phase and status.online and not busy and release is not None and
                      (status.installed is None or release > status.installed),
    })

@dataclass
class Download:
    path: Path
    digest: str
    expires: float

class FirmwareDownload(HomeAssistantView):
    url = "/api/smartway_esp32_panel/firmware/{digest}"
    name = "api:smartway_esp32_panel:firmware"
    requires_auth = False

    def __init__(self, hass):
        self.hass = hass

    async def get(self, request, digest):
        supplied_key = request.headers.get("X-SmartWay-Download", "")
        grant = self.hass.data.get(DATA_KEY, {}).get(supplied_key)
        if not grant or digest != grant.digest or monotonic() >= grant.expires:
            raise web.HTTPNotFound()
        return web.FileResponse(grant.path, headers={
            "Cache-Control": "no-store",
            "Content-Type": "application/octet-stream",
        })

@websocket_api.websocket_command({
    vol.Required("type"): "smartway_esp32_panel/update",
    PANEL_FIELD: PANEL_VALUE,
})
@websocket_api.require_admin
@websocket_api.async_response
async def start_update(hass, connection, message):
    panel = selected_panel(hass, connection, message)
    if panel is None:
        return
    status = panel.firmware
    if not status.online or status.busy:
        connection.send_error(message["id"], "panel_unavailable",
                              "An update is already running" if status.online else "The panel is offline")
        return
    cache = hass.data[CACHE_KEY]
    if cache.phase:
        connection.send_error(message["id"], "checking", "Wait for the firmware check to finish")
        return
    api = hass.config.api
    if api is None or api.use_ssl:
        connection.send_error(message["id"], "local_http_unavailable", "The panel needs the local Home Assistant HTTP listener")
        return
    try:
        release, binary = await hass.async_add_executor_job(
            read_release, Path(hass.config.path(RELEASE_DIR))
        )
    except (OSError, *INVALID):
        connection.send_error(message["id"], "invalid_release", "No complete SmartWay release is staged")
        return

    if release["sequence"] != cache.available:
        connection.send_error(message["id"], "release_changed", "Check for updates again before installing")
        return
    if panel.removed:
        connection.send_error(message["id"], "unknown_panel", "The selected panel was removed")
        return
    if not status.online or status.busy or release["sequence"] <= (status.installed or 0):
        connection.send_error(message["id"], "update_unavailable",
                              "The panel is offline" if not status.online else
                              "An update is running or this release is already installed")
        return
    key = secrets.token_hex(16)
    now = monotonic()
    grants = hass.data.setdefault(DATA_KEY, {})
    for expired in [token for token, grant in grants.items() if grant.expires <= now]:
        grants.pop(expired)
    grants[key] = Download(binary, release["sha256"], now + 300)
    payload = json.dumps({**release, "port": api.port, "download_key": key})
    status.requested(release["sequence"])
    try:
        await mqtt.async_publish(hass, f"{panel.topic}/ota", payload, qos=0, retain=False)
    except HomeAssistantError:
        status.phase = "failed"
        grants.pop(key, None)
        connection.send_error(message["id"], "mqtt_unavailable", "MQTT could not send the update request")
        return
    connection.send_result(message["id"], {"sequence": release["sequence"]})
