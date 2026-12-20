"""HA-owned bindings and state for SmartWay wall panels."""
import asyncio
from base64 import b64decode, b64encode
from copy import deepcopy
from datetime import timedelta
import gzip
from hashlib import sha256
import json
from math import isfinite
from pathlib import Path
import secrets
from time import monotonic

import voluptuous as vol

from homeassistant.components import frontend, mqtt, panel_custom, websocket_api
from homeassistant.components.climate.const import ClimateEntityFeature
from homeassistant.components.cover.const import CoverEntityFeature
from homeassistant.components.fan import FanEntityFeature
from homeassistant.components.media_player import MediaPlayerEntityFeature
from homeassistant.components.http import StaticPathConfig
from homeassistant.const import Platform
from homeassistant.exceptions import ConfigEntryNotReady, HomeAssistantError
from homeassistant.helpers import area_registry, device_registry, entity_registry
from homeassistant.helpers.dispatcher import async_dispatcher_send
from homeassistant.helpers.event import async_track_state_change_event, async_track_time_interval
from homeassistant.helpers.storage import Store
from homeassistant.util import dt as dt_util

from homeassistant.helpers.aiohttp_client import async_get_clientsession
from .firmware_cache import CACHE_KEY, FirmwareCache
from .ota import FirmwareDownload, FirmwareStatus, start_update, update_status
from .panels import DOMAIN, LEGACY_ID, PANEL_ADDED, PANEL_FIELD, PANEL_ID, PANEL_VALUE, selected_panel

MDI_DATA = f"{DOMAIN}_mdi"
HOME_MDI_DATA = f"{DOMAIN}_home_mdi"
PANEL_OPTION_KEYS = {"panels", "removed_panels"}
SCRIPT = "/smartway_esp32_panel_assets/editor.js"
MAX_WIDGETS = 12
MAX_AREAS = 8
MAX_SCENES = 4
MAX_PAGE_SCENES = 16
SCENES_PAGE_FIRMWARE = 67
SCENES_SHORTCUT_FIRMWARE = 68
CLIMATE_DIAL_FIRMWARE = 70
SCENE_FIRMWARE = 48
SCENE_SAVE_FIRMWARE = 62
SCENE_HIGHLIGHT_FIRMWARE = 63
AREA_SCENES_DOMAIN = "area_lighting_scenes"
PHOTO_BYTES = 480 * 132 * 2
CONTROL_DOMAINS = {"light", "switch", "fan", "cover", "climate", "remote", "media_player"}
PANEL_THEMES = ("slate", "graphite", "warm", "teal")
SCREENSAVER_DEFAULTS = {"mode": "off", "delay": 15, "weather": "", "clock_format": "24h"}
AC_EXTRA_ACTIONS = {"switch": "toggle", "light": "toggle", "input_boolean": "toggle", "script": "turn_on",
                    "button": "press", "input_button": "press"}
WEATHER_ICONS = {
    "clear-night": "mdi:weather-night",
    "partlycloudy": "mdi:weather-partly-cloudy",
    "exceptional": "mdi:alert-circle-outline",
}
PLATFORMS = [Platform.SENSOR, Platform.LIGHT, Platform.BINARY_SENSOR]


def read_mdi_icons(filename="mdi_icons.json.gz"):
    try:
        with gzip.open(Path(__file__).with_name(filename), "rt", encoding="ascii") as stream:
            return json.load(stream)
    except (OSError, ValueError):
        return {}


def widget_icon(state, entry, kind, icons):
    icon = state.attributes.get("icon") if state else None
    icon = icon or (entry.icon if entry else None)
    if not icon:
        icon = {
            "light": "mdi:lightbulb", "dimmer": "mdi:lightbulb",
            "switch": "mdi:toggle-switch", "climate": "mdi:thermostat",
            "fan": "mdi:fan", "remote": "mdi:remote", "media_player": "mdi:music",
        }.get(kind)
    return icons.get(icon, "") if isinstance(icon, str) else ""

def accepts_brightness(state):
    return bool(set(state.attributes.get("supported_color_modes") or []) - {"onoff", "unknown"})

def saved_widgets(options):
    if "widgets" in options:
        return options["widgets"]
    return [
        {"entity": options[entity], "label": options.get(label, "")}
        for entity, label in (("entity", "label"), ("second_entity", "second_label"))
        if options.get(entity)
    ]

def saved_pages(options):
    if "pages" in options:
        return options["pages"]
    area = options.get("area")
    return [{"area": area, "widgets": saved_widgets(options)}] if area else []

def layout_revision(pages, scenes_page=None):
    layout = [pages, scenes_page] if scenes_page else pages
    return sha256(json.dumps(layout, sort_keys=True, separators=(",", ":")).encode()).hexdigest()[:16]

def scene_state(hass, reference):
    entry = entity_registry.async_get(hass).async_get(reference)
    if entry and entry.disabled:
        return None
    entity_id = entry.entity_id if entry else reference
    return hass.states.get(entity_id) if entity_id.startswith("scene.") else None

def media_volume(state):
    if not state or state.state in ("off", "unknown", "unavailable"):
        return None
    if not state.attributes.get("supported_features", 0) & MediaPlayerEntityFeature.VOLUME_SET:
        return None
    volume = state.attributes.get("volume_level")
    if type(volume) in (float, int) and 0 <= volume <= 1:
        return round(volume * 100)
    return None


MEDIA_BUTTON_LABELS = {
    "media_previous_track": "Previous", "media_next_track": "Next",
    "media_play": "Play", "media_pause": "Pause",
    "turn_on": "Turn on",
}


def widget_features(entity_id, state, widget=None):
    domain = entity_id.partition(".")[0] if entity_id else "light"
    if not state or state.state in ("unknown", "unavailable"):
        return domain, "Unavailable", []
    current = state.state
    attrs = state.attributes
    features = attrs.get("supported_features", 0)
    if domain == "media_player":
        if current == "off":
            return domain, "Off", [(1, "turn_on", {})] if features & MediaPlayerEntityFeature.TURN_ON else []
        playing = current in ("playing", "buffering")
        center = ((MediaPlayerEntityFeature.PAUSE, "media_pause") if playing
                  else (MediaPlayerEntityFeature.PLAY, "media_play"))
        actions = [
            (index, service, {}) for index, (feature, service) in enumerate((
                (MediaPlayerEntityFeature.PREVIOUS_TRACK, "media_previous_track"),
                center,
                (MediaPlayerEntityFeature.NEXT_TRACK, "media_next_track"),
            )) if features & feature
        ]
        return domain, current.replace("_", " ").title(), actions
    if domain in {"light", "switch", "fan"}:
        if current in ("on", "off"):
            actions = [(1, "turn_off" if current == "on" else "turn_on", {})]
            kind, status = domain, current.upper()
            if domain == "light" and accepts_brightness(state):
                kind = "dimmer"
                brightness = attrs.get("brightness")
                if current == "on" and isinstance(brightness, (int, float)) and isfinite(brightness):
                    level = max(1, min(100, round(brightness * 100 / 255)))
                    status = f"ON · {level}%"
                    for index, target in ((0, max(1, level - 10)), (2, min(100, level + 10))):
                        if target != level:
                            actions.append((index, "turn_on", {"brightness_pct": target}))
            if domain == "fan" and features & FanEntityFeature.SET_SPEED:
                percentage = attrs.get("percentage")
                step = attrs.get("percentage_step") or 10
                if (current == "on" and isinstance(percentage, (int, float)) and isfinite(percentage)
                    and isinstance(step, (int, float)) and isfinite(step) and step > 0):
                    status = f"ON · {percentage:g}%"
                    for index, delta in ((0, -step), (2, step)):
                        target = round(max(1, min(100, percentage + delta)))
                        if target != percentage:
                            actions.append((index, "set_percentage", {"percentage": target}))
            return kind, status, actions
    if domain == "remote":
        widget = widget or {}
        actions = [
            (index, "send_command", {
                "command": [key["command"]],
                **({"device": widget["remote_device"]} if widget.get("remote_device") else {}),
            }) for index, key in enumerate(widget.get("remote_keys", [])) if key["command"]
        ]
        return domain, "Ready" if actions else "No buttons assigned", actions
    if domain == "cover":
        actions = [
            (index, service, {}) for index, (feature, service) in enumerate((
                (CoverEntityFeature.OPEN, "open_cover"),
                (CoverEntityFeature.STOP, "stop_cover"),
                (CoverEntityFeature.CLOSE, "close_cover"),
            )) if features & feature
        ]
        position = attrs.get("current_position")
        status = f"{current.title()} · {position}%" if isinstance(position, (int, float)) else current.title()
        return domain, status, actions
    if domain == "climate":
        actions = []
        modes = attrs.get("hvac_modes", [])
        temperature = attrs.get("temperature")
        if current == "off" and "cool" in modes:
            actions.append((1, "set_hvac_mode", {"hvac_mode": "cool"}))
        elif current != "off" and "off" in modes:
            actions.append((1, "set_hvac_mode", {"hvac_mode": "off"}))
        elif current == "off" and features & ClimateEntityFeature.TURN_ON:
            actions.append((1, "turn_on", {}))
        elif current != "off" and features & ClimateEntityFeature.TURN_OFF:
            actions.append((1, "turn_off", {}))
        step = attrs.get("target_temp_step") or 1
        low, high = attrs.get("min_temp"), attrs.get("max_temp")
        if (current != "off" and features & ClimateEntityFeature.TARGET_TEMPERATURE
            and all(isinstance(value, (int, float)) and isfinite(value)
                    for value in (temperature, step, low, high)) and step > 0 and low <= high):
            for index, delta in ((0, -step), (2, step)):
                target = round(max(low, min(high, temperature + delta)), 2)
                if target != temperature:
                    actions.append((index, "set_temperature", {"temperature": target}))
        status = current.replace("_", " ").title()
        if current != "off" and isinstance(temperature, (int, float)):
            status = f"{status} · {temperature:g}°"
        return domain, status, actions
    return domain, "Unavailable", []

def climate_options(state):
    if not state or state.state in ("unknown", "unavailable"):
        return []
    attrs = state.attributes
    features = attrs.get("supported_features", 0)
    result = []
    for feature, source, field, heading in (
        (None, "hvac_modes", "hvac_mode", "Mode"),
        (ClimateEntityFeature.FAN_MODE, "fan_modes", "fan_mode", "Fan"),
        (ClimateEntityFeature.SWING_MODE, "swing_modes", "swing_mode", "Swing"),
        (ClimateEntityFeature.SWING_HORIZONTAL_MODE, "swing_horizontal_modes", "swing_horizontal_mode", "Horizontal swing"),
        (ClimateEntityFeature.PRESET_MODE, "preset_modes", "preset_mode", "Preset"),
    ):
        if feature is None or features & feature:
            for item in attrs.get(source) or []:
                if isinstance(item, str):
                    active = state.state if field == "hvac_mode" else attrs.get(field)
                    selected = " (active)" if item == active else ""
                    result.append((f"{heading} · {item.replace('_', ' ').title()}{selected}",
                                   f"set_{field}", {field: item}))
    step = attrs.get("target_temp_step") or 1
    low, high = attrs.get("min_temp"), attrs.get("max_temp")
    cold, warm = attrs.get("target_temp_low"), attrs.get("target_temp_high")
    if (features & ClimateEntityFeature.TARGET_TEMPERATURE_RANGE
        and all(isinstance(value, (int, float)) and isfinite(value)
                for value in (step, low, high, cold, warm)) and step > 0):
        for field, value, lower, upper in (
            ("target_temp_low", cold, low, warm),
            ("target_temp_high", warm, cold, high),
        ):
            for delta in (-step, step):
                target = round(max(lower, min(upper, value + delta)), 2)
                if target == value:
                    continue
                settings = {"target_temp_low": cold, "target_temp_high": warm, field: target}
                name = "Range low" if field == "target_temp_low" else "Range high"
                result.append((f"{name} · {target:g}°", "set_temperature", settings))
    humidity = attrs.get("humidity")
    min_humidity, max_humidity = attrs.get("min_humidity"), attrs.get("max_humidity")
    if (features & ClimateEntityFeature.TARGET_HUMIDITY and all(
        isinstance(value, (int, float)) and isfinite(value)
        for value in (humidity, min_humidity, max_humidity)
    )):
        for target in (round(max(min_humidity, humidity - 5)), round(min(max_humidity, humidity + 5))):
            if target != humidity:
                result.append((f"Humidity · {target}%", "set_humidity", {"humidity": target}))
    return result[:36]

def climate_card_options(state):
    if not state or state.state in ("unknown", "unavailable"):
        return []
    attrs = state.attributes
    controls = [("Mode", "hvac_mode", state.state, attrs.get("hvac_modes"))]
    if attrs.get("supported_features", 0) & ClimateEntityFeature.FAN_MODE or attrs.get("fan_mode"):
        controls.append(("Fan", "fan_mode", attrs.get("fan_mode"), attrs.get("fan_modes")))
    result = []
    for caption, field, current, available in controls:
        choices = list(dict.fromkeys(value for value in available or [] if isinstance(value, str)))
        value = current.replace("_", " ").title() if isinstance(current, str) else "—"
        target = choices[(choices.index(current) + 1) % len(choices)] if current in choices else (
            choices[0] if choices else None
        )
        result.append((f"{caption}: {value}"[:40], f"set_{field}",
                       {field: target} if target is not None and target != current else None))
    return result

def cover_level(state):
    if not state or state.state in ("unknown", "unavailable"):
        return None
    position = state.attributes.get("current_position")
    if (state.attributes.get("supported_features", 0) & CoverEntityFeature.SET_POSITION
        and type(position) in (int, float) and isfinite(position) and 0 <= position <= 100):
        return round(position)
    return None

def climate_readings(state, previous_setpoint="", temperature_unit="°C"):
    if not state or state.state in ("unknown", "unavailable"):
        return {}, previous_setpoint
    attrs = state.attributes

    def number(key, temperature=True):
        value = attrs.get(key)
        if type(value) not in (int, float) or not isfinite(value):
            return ""
        if temperature and temperature_unit == "°F":
            value = (value - 32) * 5 / 9
        return f"{value:.1f}".rstrip("0").rstrip(".")

    room, humidity = number("current_temperature"), number("current_humidity", temperature=False)
    target = number("temperature")
    low, high = number("target_temp_low"), number("target_temp_high")
    if state.state == "heat_cool" and low and high:
        setpoint = f"{low}–{high}°C"
    elif target:
        setpoint = f"{target}°C"
    else:
        setpoint = f"{low}–{high}°C" if low and high else ""
    last = not setpoint and state.state == "off" and bool(previous_setpoint)
    return {
        "room": f"{room}°C" if room else "",
        "humidity": f"{humidity}%H" if humidity else "",
        "setpoint": previous_setpoint if last else setpoint,
        "last": last,
    }, setpoint or previous_setpoint

def climate_direct_choices(state, widget=None):
    if not state or state.state in ("unknown", "unavailable"):
        return []
    attrs = state.attributes
    widget = widget or {}
    groups = []
    for title, field, current, key in (
        ("Mode", "hvac_mode", state.state, "hvac_modes"),
        ("Fan speed", "fan_mode", attrs.get("fan_mode"), "fan_modes"),
        ("Swing", "swing_mode", attrs.get("swing_mode"), "swing_modes"),
        ("Horizontal swing", "swing_horizontal_mode", attrs.get("swing_horizontal_mode"), "swing_horizontal_modes"),
        ("Preset", "preset_mode", attrs.get("preset_mode"), "preset_modes"),
    ):
        values = list(dict.fromkeys(value for value in attrs.get(key) or []
                                    if isinstance(value, str) and value))
        if key in widget:
            values = [value for value in values if value in widget[key]]
        values = values[:32]
        labels = [
            (" ".join(value.replace("_", " ").split()).title().encode("utf-8")[:28]
             .decode("utf-8", errors="ignore") or str(index + 1))
            for index, value in enumerate(values)
        ]
        groups.append((title, field, current, values, labels))
    return groups

def climate_dial_level(state):
    attrs = state.attributes
    low, high = attrs.get("min_temp"), attrs.get("max_temp")
    target = attrs.get("temperature")
    if state.state == "heat_cool":
        cold, warm = attrs.get("target_temp_low"), attrs.get("target_temp_high")
        if all(type(value) in (int, float) and isfinite(value) for value in (cold, warm)):
            target = (cold + warm) / 2
    if (state.state not in ("off", "unknown", "unavailable")
        and all(type(value) in (int, float) and isfinite(value) for value in (low, high, target))
        and low < high):
        return round(100 * (max(low, min(high, target)) - low) / (high - low))
    return None

def climate_choice_fields(title, field, current, values, labels, modern):
    caption = current.replace("_", " ").title()[:28] if isinstance(current, str) else ""
    active = values.index(current) if current in values else -1
    if modern and field in ("fan_mode", "swing_mode", "swing_horizontal_mode"):
        return {
            "cycle": field, "current": caption, "active": active, "count": len(values),
            "value": current[:40] if isinstance(current, str) else "",
        }
    return {"title": title, "labels": labels, "current": caption, "active": active}

def entities_by_area(hass):
    devices = device_registry.async_get(hass)
    result = {}
    entities = entity_registry.async_get(hass).entities.values()
    for entity in sorted(entities, key=lambda entity: entity.entity_id):
        if entity.domain not in CONTROL_DOMAINS or entity.disabled:
            continue
        device = devices.async_get(entity.device_id) if entity.device_id else None
        area_id = entity.area_id or (device.area_id if device else None)
        result.setdefault(area_id, []).append({
            "id": entity.id,
            "domain": entity.domain,
            "name": entity.name or entity.original_name or entity.entity_id,
            "entity_id": entity.entity_id,
        })
    return result

HOME_AREA = "__smartway_home__"
SCENES_PAGE = "__smartway_scenes__"

def home_photo(photos):
    """Pack eight 120 × 66 thumbnails into the existing photo transport."""
    if not any(photos):
        return None
    pixels = bytearray(PHOTO_BYTES)
    for index, photo in enumerate(photos):
        if not photo:
            continue
        source = b64decode(photo["pixels"])
        for row in range(66):
            start = ((index // 4 * 66 + row) * 480 + index % 4 * 120) * 2
            source_row = row * 2 * 480 * 2
            for column in range(120):
                offset = source_row + (120 + column * 2) * 2
                target = start + column * 2
                pixels[target:target + 2] = source[offset:offset + 2]
    return {"id": sha256(pixels).hexdigest()[:24], "pixels": b64encode(pixels).decode("ascii")}

class Panel:
    def __init__(self, hass, entry, panel_id):
        self.hass = hass
        self.entry = entry
        self.id = panel_id
        self.name = "Entrance Panel" if panel_id == LEGACY_ID else panel_id.replace("_", " ").strip().title() or panel_id
        self.topic = f"smartway/{panel_id}"
        self.firmware = FirmwareStatus()
        self.removed = False
        self.unsubscribe = []
        self.commands = {}
        self.area = None
        self.climate_menu = None
        self.scene_feedback = None
        self.selected_scenes = {}
        self.climate_setpoints = {}
        self.unsubscribe_state = None
        self.lock = asyncio.Lock()
        photo_key = f"{DOMAIN}.photos.{entry.entry_id}"
        if panel_id != LEGACY_ID:
            photo_key = f"{photo_key}.{panel_id}"
        self.photo_store = Store(hass, 1, photo_key, atomic_writes=True)
        self.photos = {}
        self.photo_retry = {}
        self.home_photo_key = None
        self.home_photo_cache = None

    @property
    def options(self):
        root = self.entry.options
        if self.id == LEGACY_ID:
            return {key: value for key, value in root.items() if key not in PANEL_OPTION_KEYS}
        return root.get("panels", {}).get(self.id, {})

    def save_options(self, options):
        root = self.entry.options
        panels = root.get("panels", {})
        if self.id == LEGACY_ID:
            options = {**options, **{key: root[key] for key in PANEL_OPTION_KEYS if key in root}}
        else:
            options = {**root, "panels": {**panels, self.id: options}}
        self.hass.config_entries.async_update_entry(self.entry, options=options)

    def entity_id(self, widget):
        entity = entity_registry.async_get(self.hass).async_get(widget["entity"])
        return entity.entity_id if entity and not entity.disabled else None

    def listen(self):
        if self.unsubscribe_state:
            self.unsubscribe_state()
        entities = [entity_id for page in saved_pages(self.options)
                    for widget in page["widgets"] if (entity_id := self.entity_id(widget))]
        if (motion := self.options.get("motion_sensor")) and motion not in entities:
            entities.append(motion)
        self.unsubscribe_state = (
            async_track_state_change_event(self.hass, entities, self.changed)
            if entities else None
        )

    def stop_listening(self):
        for unsubscribe in self.unsubscribe:
            unsubscribe()
        self.unsubscribe.clear()
        if self.unsubscribe_state:
            self.unsubscribe_state()
            self.unsubscribe_state = None

    async def changed(self, _event):
        async with self.lock:
            if self.removed:
                return
            event_data = getattr(_event, "data", None)
            if event_data and event_data.get("entity_id") == self.options.get("motion_sensor"):
                new, old = event_data.get("new_state"), event_data.get("old_state")
                if new and new.state == "on" and (not old or old.state != "on"):
                    await mqtt.async_publish(self.hass, f"{self.topic}/display/set",
                                             '{"on":true}', qos=0, retain=False)
                return
            if event_data and str(event_data.get("entity_id", "")).startswith("climate."):
                entity_id = event_data["entity_id"]
                cached = self.climate_setpoints.get(entity_id, "")
                for key in ("old_state", "new_state"):
                    _, cached = climate_readings(event_data.get(key), cached, self.hass.config.units.temperature_unit)
                if cached:
                    self.climate_setpoints[entity_id] = cached
            await self.publish()

    async def ready(self, message):
        if message.retain:
            return
        async with self.lock:
            if message.payload == "refresh":
                self.commands.clear()
                await self.publish()
                return
            if message.payload != "start":
                try:
                    boot = json.loads(message.payload)
                except (TypeError, ValueError):
                    return
                if not isinstance(boot, dict) or not boot.get("boot"):
                    return
                self.firmware.booted(boot)
                return
            self.area = None
            self.climate_menu = None
            self.scene_feedback = None
            self.commands.clear()
            await self.publish()

    def command(self, entity_id, state, domain, service, data):
        token = secrets.token_hex(12)
        self.commands[token] = (entity_id, state, domain, service, data, monotonic() + 6)
        return token

    async def publish(self):
        if self.removed:
            return
        now = monotonic()
        self.commands = {token: command for token, command in self.commands.items()
                         if command[-1] > now}
        pages = saved_pages(self.options)
        scene_settings = self.options.get("scenes_page", {})
        has_scenes_page = scene_settings.get("enabled") and (self.firmware.installed or 0) >= SCENES_PAGE_FIRMWARE
        navigation = pages + ([{"area": SCENES_PAGE, "widgets": [], "scenes": scene_settings["scenes"]}]
                              if has_scenes_page else [])
        registry = area_registry.async_get(self.hass)
        index = next((i for i, page in enumerate(navigation) if page["area"] == self.area), 0)
        configured_columns = self.options.get("home_columns", 0)
        columns = configured_columns if (self.firmware.installed or 0) >= 45 else 0
        home = bool(columns and navigation and self.area in (None, HOME_AREA))
        page = ({"area": HOME_AREA, "widgets": []} if home else
                navigation[index] if navigation else {"area": "", "widgets": []})
        scenes_page = page["area"] == SCENES_PAGE
        if not configured_columns or self.firmware.installed is not None:
            self.area = page["area"]
        area = registry.async_get_area(page["area"]) if page["area"] else None
        snapshot = {
            "id": page["area"],
            "layout_revision": layout_revision(pages, scene_settings),
            "screen_off_seconds": self.options.get("screen_off_seconds", 0),
            "click_sound": self.options.get("click_sound", True),
            "theme": self.options.get("theme", "slate"),
            "name": ((self.options.get("home_title") or "Home") if home
                     else "Scenes" if scenes_page else area.name if area else "Panel")[:36],
            "number": index + 1,
            "count": len(navigation),
            "prev": self.command(None, self.area, None, None, navigation[index-1]["area"]) if index else "",
            "next": self.command(None, self.area, None, None, navigation[index+1]["area"])
                    if index + 1 < len(navigation) else "",
            "widgets": [],
        }
        icons = self.hass.data.get(MDI_DATA, {})
        home_masks = []
        prefetch = None
        if columns and navigation:
            if home:
                snapshot.update(prev="", next="", home_columns=columns, areas=[])
                large_icons = self.hass.data.get(HOME_MDI_DATA, {}) if (self.firmware.installed or 0) >= 55 else {}
                for entry in pages:
                    area_id = entry["area"]
                    room = registry.async_get_area(area_id)
                    icon_name = getattr(room, "icon", None)
                    has_photo = area_id in self.photos
                    snapshot["areas"].append({
                        "name": (room.name if room else "Unavailable area")[:36],
                        "token": self.command(None, HOME_AREA, None, None, area_id),
                        "icon": icons.get(icon_name, ""),
                        "photo": has_photo,
                    })
                    home_masks.append(large_icons.get(icon_name, "") if not has_photo else "")
                    if has_photo and (self.firmware.installed or 0) >= 57:
                        room_photo = self.photos[area_id]
                        snapshot["areas"][-1]["photo_id"] = room_photo["id"]
                        cached = self.firmware.cached_photos
                        if prefetch is None and cached is not None and room_photo["id"] not in cached:
                            prefetch = room_photo
                if has_scenes_page:
                    token = self.command(None, HOME_AREA, None, None, SCENES_PAGE)
                    if self.firmware.installed >= SCENES_SHORTCUT_FIRMWARE:
                        snapshot["scenes_shortcut"] = token
                        snapshot["scenes_shortcut_icon"] = icons.get("mdi:palette", "")
                    else:
                        snapshot["areas"].append({"name": "Scenes", "token": token,
                                                  "icon": icons.get("mdi:palette", "")})
                        home_masks.append(large_icons.get("mdi:palette", ""))
            else:
                snapshot["home"] = self.command(None, self.area, None, None, HOME_AREA)
        if scenes_page:
            snapshot["scenes_page"] = True
        saver = self.options.get("screensaver", SCREENSAVER_DEFAULTS)
        local = dt_util.now()
        weather = self.hass.states.get(saver["weather"]) if saver["weather"] else None
        conditions = ""
        weather_temperature = ""
        weather_icon = ""
        if weather and weather.state not in ("unknown", "unavailable"):
            icon_name = WEATHER_ICONS.get(weather.state, f"mdi:weather-{weather.state}")
            icons = self.hass.data.get(MDI_DATA, {})
            weather_icon = icons.get(icon_name, icons.get("mdi:cloud-outline", ""))
            conditions = "Partly cloudy" if weather.state == "partlycloudy" else (
                weather.state.replace("-", " ").replace("_", " ").capitalize()
            )
            temperature = weather.attributes.get("temperature")
            unit = weather.attributes.get("temperature_unit") or self.hass.config.units.temperature_unit
            if type(temperature) in (int, float) and isfinite(temperature):
                weather_temperature = f"{temperature:g} {unit}"
        snapshot["screensaver"] = {
            "mode": saver["mode"], "delay": saver["delay"],
            "clock": local.hour * 3600 + local.minute * 60 + local.second,
            "weather": conditions[:48],
            "temperature": weather_temperature[:24],
            "weather_icon": weather_icon,
            "clock_format": saver.get("clock_format", "24h"),
        }
        for widget in page["widgets"]:
            entity_id = self.entity_id(widget)
            state = self.hass.states.get(entity_id) if entity_id else None
            kind, status, actions = widget_features(entity_id, state, widget)
            domain = entity_id.partition(".")[0] if entity_id else ""
            buttons = ["", "", ""]
            for button, service, data in actions:
                buttons[button] = self.command(entity_id, state.state, domain, service, data)
            name = widget["label"] or (state.name if state else entity_id) or "Unavailable"
            tile = {"kind": kind, "label": name[:80 if kind in ("light", "dimmer") else 36],
                    "state": status[:32], "buttons": buttons}
            if state:
                tile["on"] = state.state not in ("off", "closed", "unknown", "unavailable")
            if kind == "dimmer":
                brightness = state.attributes.get("brightness")
                level = (round(brightness * 100 / 255) if state.state == "on" and
                         isinstance(brightness, (int, float)) and isfinite(brightness) else 0)
                tile["level"] = max(0, min(100, level))
                tile["level_request"] = self.command(entity_id, state.state, "light", "brightness_slider", {})
            if kind == "cover" and state:
                tile["vertical"] = state.attributes.get("device_class") != "curtain"
                if (position := cover_level(state)) is not None:
                    tile["level"] = position
                    tile["level_request"] = self.command(entity_id, state.state, "cover", "position_slider", {})
            if kind == "climate":
                tile["readings"], cached = climate_readings(
                    state, self.climate_setpoints.get(entity_id, ""), self.hass.config.units.temperature_unit
                )
                if cached:
                    self.climate_setpoints[entity_id] = cached
                modern_climate = (self.firmware.installed or 0) >= CLIMATE_DIAL_FIRMWARE
                if modern_climate and state:
                    tile["readings"]["mode"] = state.state
                    if (dial := climate_dial_level(state)) is not None:
                        tile["readings"]["dial"] = dial
                tile["inline"] = [
                    [caption, self.command(entity_id, state.state, domain, service, data) if data else ""]
                    for caption, service, data in climate_card_options(state)
                ]
                tile["choices"] = [
                    {**climate_choice_fields(title, field, current, values, labels, modern_climate),
                     "token": self.command(entity_id, state.state, "climate", "direct_choice",
                                           {"field": field, "values": values}) if values else ""}
                    for title, field, current, values, labels in climate_direct_choices(state, widget)
                    if field in ("hvac_mode", "fan_mode") or current or values
                ]
                extras = widget.get("ac_buttons", [])
                if extras and state and state.state not in ("unknown", "unavailable"):
                    tile["choices"].append({
                        "title": "Extra controls", "labels": [
                            button["label"].encode("utf-8")[:28].decode("utf-8", errors="ignore")
                            for button in extras
                        ],
                        "token": self.command(entity_id, state.state, domain, "ac_extra",
                                              [button["target"] for button in extras]),
                    })
            if kind == "remote":
                tile["labels"] = [
                    (key["label"] or str(i + 1)) if key["command"] else ""
                    for i, key in enumerate(widget.get("remote_keys", []))
                ]
            if kind == "media_player":
                tile["on"] = bool(state and state.state == "playing")
                labels = ["", "", ""]
                for index, service, _ in actions:
                    labels[index] = MEDIA_BUTTON_LABELS[service]
                tile["labels"] = labels
                if state and state.state not in ("off", "unknown", "unavailable"):
                    title = state.attributes.get("media_title")
                    if isinstance(title, str) and title.strip():
                        tile["label"] = title[:72]
                        details = [state.attributes.get(key) for key in ("media_artist", "media_album_name")]
                    else:
                        details = [state.attributes.get("source")]
                    subtitle = " · ".join(value for value in details if isinstance(value, str) and value.strip())
                    tile["state"] = subtitle[:80] or status
                    if (volume := media_volume(state)) is not None:
                        tile["level"] = volume
                        tile["level_request"] = self.command(
                            entity_id, state.state, domain, "volume_slider", {}
                        )
            if kind == "climate" and (options := climate_options(state)):
                tile["more"] = self.command(entity_id, state.state, "panel", "climate_menu", {})
                if self.climate_menu == entity_id:
                    snapshot["menu"] = {
                        "name": name[:36],
                        "close": self.command(entity_id, state.state, "panel", "close_menu", {}),
                        "items": [
                            [label[:40], self.command(entity_id, state.state, domain, service, data)]
                            for label, service, data in options
                        ],
                    }
            snapshot["widgets"].append(tile)
        scene_icons = []
        sequence = self.firmware.installed or 0
        show_scene_state = sequence >= SCENE_HIGHLIGHT_FIRMWARE
        selected_scene = self.selected_scenes.get(self.area) if show_scene_state else None
        manager = self.hass.data.get(AREA_SCENES_DOMAIN) if sequence >= SCENE_SAVE_FIRMWARE else None
        presets = manager.panel_presets(area.id) if manager and area else {}
        managed_ids = {preset["entity_id"]: slot for slot, preset in presets.items() if preset["entity_id"]}
        shown_presets = set()

        def managed_scene(slot, preset, name):
            shown_presets.add(slot)
            command_id = f"{AREA_SCENES_DOMAIN}:{area.id}:{slot}"
            return {
                "name": name[:36],
                "token": self.command(command_id, self.area, AREA_SCENES_DOMAIN, "recall", slot)
                         if preset["can_recall"] else "",
                **({"selected": True} if selected_scene == command_id else {}),
                **({"matched": True} if show_scene_state and preset["matched"] else {}),
                **({
                    "save": self.command(command_id, self.area, AREA_SCENES_DOMAIN, "save", slot),
                    "save_id": sha256(command_id.encode()).hexdigest()[:24],
                } if preset["can_save"] else {}),
            }

        if (area or scenes_page) and sequence >= SCENE_FIRMWARE and (page.get("scenes") or presets):
            snapshot["scenes"] = []
            registry = entity_registry.async_get(self.hass)
            for scene in page.get("scenes", []):
                reference = scene["entity"]
                state = scene_state(self.hass, reference)
                entry = registry.async_get(reference)
                target = state.entity_id if state else entry.entity_id if entry else reference
                icon = (scene.get("icon") or (state.attributes.get("icon") if state else None)
                        or (entry.icon if entry else None) or "mdi:palette")
                scene_icons.append(icons.get(icon, ""))
                if (slot := managed_ids.get(target)) is not None:
                    preset = presets[slot]
                    scene_icons[-1] = icons.get(scene.get("icon") or preset["icon"], "")
                    snapshot["scenes"].append(managed_scene(slot, preset, scene["label"].strip() or preset["name"]))
                    continue
                snapshot["scenes"].append({
                    "name": (scene["label"].strip() or (state.name if state else "Unavailable scene"))[:36],
                    "token": self.command(state.entity_id, self.area, "scene", "turn_on", reference)
                             if state and state.state != "unavailable" else "",
                    **({"selected": True} if selected_scene == reference else {}),
                })
            for slot, preset in presets.items():
                if slot not in shown_presets:
                    snapshot["scenes"].append(managed_scene(slot, preset, preset["name"]))
                    scene_icons.append(icons.get(preset["icon"], ""))
        if self.scene_feedback and now < self.scene_feedback[3]:
            snapshot["scene_feedback"] = self.scene_feedback[:3]
        photo = self.photos.get(self.area)
        header_photo = None
        if home:
            photos = [self.photos.get(entry["area"]) for entry in pages]
            key = tuple(item["id"] if item else None for item in photos)
            if key != self.home_photo_key:
                self.home_photo_cache = home_photo(photos)
                self.home_photo_key = key
            photo = self.home_photo_cache
            if (self.firmware.installed or 0) >= 55:
                header_photo = self.photos.get(HOME_AREA)
                if header_photo:
                    snapshot["home_header"] = header_photo["id"]
        if photo:
            snapshot["photo"] = photo["id"]
        payload = json.dumps(snapshot, ensure_ascii=False, separators=(",", ":"))
        while len(payload.encode("utf-8")) > 7900 and snapshot.get("menu", {}).get("items"):
            snapshot["menu"]["items"].pop()
            payload = json.dumps(snapshot, ensure_ascii=False, separators=(",", ":"))
        if len(payload.encode("utf-8")) > 7900 and "scenes_shortcut_icon" in snapshot:
            snapshot.pop("scenes_shortcut_icon")
            payload = json.dumps(snapshot, ensure_ascii=False, separators=(",", ":"))
        if len(payload.encode("utf-8")) > 7900:
            # Keep the core dashboard usable when many AC controls compete for one layout.
            for tile in reversed(snapshot["widgets"]):
                choices = tile.get("choices", [])
                while len(choices) > 2 and len(payload.encode("utf-8")) > 7900:
                    choices.pop()
                    payload = json.dumps(snapshot, ensure_ascii=False, separators=(",", ":"))
                if len(payload.encode("utf-8")) <= 7900:
                    break
        while len(payload.encode("utf-8")) > 7900 and snapshot.get("scenes"):
            snapshot["scenes"].pop()
            payload = json.dumps(snapshot, ensure_ascii=False, separators=(",", ":"))
        remaining = 7900 - len(payload.encode("utf-8"))
        registry = entity_registry.async_get(self.hass)
        added = False
        for room, mask in zip(snapshot.get("areas", []), home_masks):
            extra = len(mask) - len(room["icon"])
            if mask and extra <= remaining:
                room["icon"] = mask
                remaining -= extra
                added = True
        if area and (self.firmware.installed or 0) >= 46:
            detail_icon = (self.hass.data.get(HOME_MDI_DATA, {}).get(area.icon)
                           if (self.firmware.installed or 0) >= 56 else None)
            for area_icon in (detail_icon, icons.get(area.icon)):
                if not area_icon:
                    continue
                size = len(area_icon) + len(',"area_icon":""')
                if size <= remaining:
                    snapshot["area_icon"] = area_icon
                    remaining -= size
                    added = True
                    break
        for scene, mask in zip(snapshot.get("scenes", []), scene_icons):
            size = len(mask) + len(',"icon":""')
            if mask and size <= remaining:
                scene["icon"] = mask
                remaining -= size
                added = True
        for widget, tile in zip(page["widgets"], snapshot["widgets"]):
            entity_id = self.entity_id(widget)
            mask = widget_icon(self.hass.states.get(entity_id) if entity_id else None,
                               registry.async_get(entity_id) if entity_id else None, tile["kind"], icons)
            size = len(mask) + len(',"mdi":""')
            if mask and size <= remaining:
                tile["mdi"] = mask
                remaining -= size
                added = True
        if added:
            payload = json.dumps(snapshot, ensure_ascii=False, separators=(",", ":"))
        await mqtt.async_publish(
            self.hass, f"{self.topic}/layout", payload, qos=0, retain=False,
        )
        if self.firmware.online:
            for kind, pending, received in (
                ("area", photo, self.firmware.photo_id),
                ("home", header_photo, self.firmware.home_photo_id),
                ("prefetch", prefetch, ""),
            ):
                if not pending or received is None or received == pending["id"]:
                    continue
                last_id, retry_at = self.photo_retry.get(kind, ("", 0))
                if last_id == pending["id"] and now < retry_at:
                    continue
                await mqtt.async_publish(
                    self.hass, f"{self.topic}/photo",
                    pending["id"].encode("ascii") + b64decode(pending["pixels"]), qos=0, retain=False,
                )
                self.photo_retry[kind] = (pending["id"], now + 5)
                break
        # The previous firmware can still show and control the first area's lights.
        first_widgets = pages[0]["widgets"] if pages else []
        legacy_lights = [widget for widget in first_widgets
                         if (self.entity_id(widget) or "").startswith("light.")]
        for slot in range(MAX_WIDGETS):
            widget = legacy_lights[slot] if slot < len(legacy_lights) else None
            entity_id = self.entity_id(widget) if widget else None
            state = self.hass.states.get(entity_id) if entity_id else None
            actual = state.state if state and state.state in ("on", "off") else "unavailable"
            token = (self.command(entity_id, actual, "light", "turn_off" if actual == "on"
                                  else "turn_on", {}) if actual != "unavailable" else "-")
            label = widget["label"] or (state.name if state else entity_id) if widget else ""
            if not label and slot == 0:
                label = "Choose a light in HA"
            name = (label or "").replace("|", " ").replace("\n", " ")[:36]
            topic = f"{self.topic}/view" if slot == 0 else f"{self.topic}/view/{slot + 1}"
            await mqtt.async_publish(
                self.hass, topic, f"{token}|{actual}|{name}", qos=0, retain=False,
            )

    async def touch(self, message):
        if message.retain:
            return
        async with self.lock:
            if self.removed:
                return
            token, separator, raw_level = message.payload.partition(":")
            if separator and (not raw_level.isascii() or not raw_level.isdecimal()
                              or len(raw_level) > 3 or int(raw_level) > 100):
                return
            command = self.commands.pop(token, None)
            if not command or monotonic() >= command[-1]:
                return
            entity_id, expected, domain, service, data, _expires = command
            if bool(separator) != (service in ("brightness_slider", "position_slider", "volume_slider", "direct_choice", "ac_extra")):
                return
            if entity_id is None:
                if expected == self.area:
                    self.area = data
                    self.climate_menu = None
                    self.commands.clear()
            elif domain == "panel":
                if service == "climate_menu":
                    self.climate_menu = entity_id
                elif service == "close_menu":
                    self.climate_menu = None
            elif domain == AREA_SCENES_DOMAIN:
                manager = self.hass.data.get(AREA_SCENES_DOMAIN)
                if expected != self.area or not manager or not any(
                    page["area"] == expected for page in saved_pages(self.options)
                ):
                    return
                preset = manager.panel_presets(expected).get(data)
                if service == "save":
                    try:
                        if not preset or not preset["can_save"]:
                            raise HomeAssistantError("This preset is no longer available")
                        skipped = await manager.save_from_panel(expected, data)
                        result = f"Saved. {len(skipped)} unavailable." if skipped else "Preset saved."
                        saved = True
                    except HomeAssistantError as error:
                        result = str(error)[:140]
                        saved = False
                    self.scene_feedback = (token, result, saved, monotonic() + 10)
                elif preset and preset["can_recall"]:
                    try:
                        await manager.activate(expected, data, None)
                    except HomeAssistantError:
                        pass
                    else:
                        self.selected_scenes[expected] = entity_id
            elif domain == "scene":
                page = next((page for page in saved_pages(self.options)
                             if page["area"] == self.area), None)
                if self.area == SCENES_PAGE:
                    settings = self.options.get("scenes_page", {})
                    page = settings if settings.get("enabled") else None
                state = scene_state(self.hass, data)
                if (expected == self.area and page
                    and any(scene["entity"] == data for scene in page.get("scenes", []))
                    and state and state.entity_id == entity_id and state.state != "unavailable"
                    and self.hass.services.has_service("scene", "turn_on")):
                    self.commands = {key: pending for key, pending in self.commands.items()
                                     if pending[0] != entity_id}
                    await self.hass.services.async_call(
                        "scene", "turn_on", {"entity_id": entity_id}, blocking=True
                    )
                    self.selected_scenes[expected] = data
            else:
                state = self.hass.states.get(entity_id)
                if state and state.state == expected:
                    if service == "ac_extra":
                        index = int(raw_level)
                        if index >= len(data):
                            return
                        target = self.hass.states.get(data[index])
                        if target and target.state not in ("unknown", "unavailable"):
                            action = AC_EXTRA_ACTIONS.get(target.domain)
                            if action and self.hass.services.has_service(target.domain, action):
                                self.commands = {key: pending for key, pending in self.commands.items()
                                                 if pending[0] != entity_id}
                                await self.hass.services.async_call(
                                    target.domain, action, {"entity_id": target.entity_id}, blocking=True
                                )
                        await self.publish()
                        return
                    if service == "direct_choice":
                        index = int(raw_level)
                        if index < len(data["values"]):
                            field = data["field"]
                            target = data["values"][index]
                            if any(key == field and target in choices and target != current
                                   for _, key, current, choices, _ in climate_direct_choices(state)):
                                self.commands = {key: pending for key, pending in self.commands.items()
                                                 if pending[0] != entity_id}
                                await self.hass.services.async_call(
                                    "climate", f"set_{field}", {"entity_id": entity_id, field: target},
                                    blocking=True,
                                )
                        await self.publish()
                        return
                    if service in ("brightness_slider", "position_slider", "volume_slider"):
                        level = int(raw_level)
                        slider_action = None
                        if service == "brightness_slider" and state.state in ("on", "off") and accepts_brightness(state):
                            slider_action = ("turn_on", {"brightness_pct": level}) if level else ("turn_off", {})
                        if service == "position_slider" and cover_level(state) is not None:
                            slider_action = ("set_cover_position", {"position": level})
                        if service == "volume_slider" and media_volume(state) is not None:
                            slider_action = ("volume_set", {"volume_level": level / 100})
                        if slider_action:
                            action, parameters = slider_action
                            self.commands = {token: pending for token, pending in self.commands.items()
                                             if pending[0] != entity_id}
                            await self.hass.services.async_call(
                                domain, action, {"entity_id": entity_id, **parameters},
                                blocking=True,
                            )
                        await self.publish()
                        return
                    # Revalidate service and parameters against the live entity state.
                    widget = next((widget for page in saved_pages(self.options)
                                   for widget in page["widgets"]
                                   if self.entity_id(widget) == entity_id), None) if domain == "remote" else None
                    _, _, choices = widget_features(entity_id, state, widget)
                    if domain == "climate":
                        choices += [(None, action, params)
                                    for _, action, params in climate_card_options(state) if params]
                    if domain == "climate" and self.climate_menu == entity_id:
                        choices += [(None, action, params)
                                    for _, action, params in climate_options(state)]
                    if any(action == service and params == data for _, action, params in choices):
                        self.commands = {token: pending for token, pending in self.commands.items()
                                         if pending[0] != entity_id}
                        await self.hass.services.async_call(
                            domain, service, {"entity_id": entity_id, **data}, blocking=True
                        )
            await self.publish()

PANEL_SCENE = {
    vol.Required("entity"): vol.All(str, vol.Length(min=1, max=255)),
    vol.Required("label"): vol.All(str, vol.Length(max=36)),
    vol.Required("icon"): vol.All(str, vol.Length(max=80)),
}
SCENES_PAGE_SETTINGS = {
    vol.Required("enabled"): bool,
    vol.Required("scenes"): vol.All([PANEL_SCENE], vol.Length(max=MAX_PAGE_SCENES)),
}

DISPLAY_SETTINGS = {
    vol.Optional("motion_sensor"): vol.Any("", vol.Match(r"^binary_sensor\.[a-z0-9_]+\Z")),
    vol.Optional("screen_off_seconds"): vol.Any(0, vol.All(int, vol.Range(min=15, max=86400))),
    vol.Optional("click_sound"): bool,
    vol.Optional("home_columns"): vol.In((0, 2, 3)),
    vol.Optional("home_title"): vol.All(str, vol.Strip, vol.Length(max=36)),
    vol.Optional("scenes_page"): SCENES_PAGE_SETTINGS,
    vol.Optional("theme"): vol.In(PANEL_THEMES),
    vol.Optional("screensaver"): {
        vol.Required("mode"): vol.In(("off", "digital", "analog")),
        vol.Required("delay"): vol.All(int, vol.Range(min=5, max=86400)),
        vol.Required("weather"): vol.Any("", vol.Match(r"^weather\.[a-z0-9_]+$")),
        vol.Optional("clock_format", default="24h"): vol.In(("12h", "24h")),
    },
}
PANEL_BINDING = {
    vol.Optional("scenes_page"): SCENES_PAGE_SETTINGS,
    vol.Required("pages"): vol.All([{
        vol.Required("area"): str,
        vol.Optional("scenes"): vol.All([PANEL_SCENE], vol.Length(max=MAX_SCENES)),
        vol.Required("widgets"): vol.All([{
            vol.Required("entity"): str,
            vol.Required("label"): vol.All(str, vol.Length(max=36)),
            vol.Optional("remote_device"): vol.All(str, vol.Length(max=80)),
            vol.Optional("hvac_modes"): vol.All([vol.All(str, vol.Length(max=80))], vol.Length(max=32)),
            vol.Optional("fan_modes"): vol.All([vol.All(str, vol.Length(max=80))], vol.Length(max=32)),
            vol.Optional("swing_modes"): vol.All([vol.All(str, vol.Length(max=80))], vol.Length(max=32)),
            vol.Optional("swing_horizontal_modes"): vol.All([vol.All(str, vol.Length(max=80))], vol.Length(max=32)),
            vol.Optional("preset_modes"): vol.All([vol.All(str, vol.Length(max=80))], vol.Length(max=32)),
            vol.Optional("ac_buttons"): vol.All([{
                vol.Required("label"): vol.All(str, vol.Strip, vol.Length(min=1, max=20)),
                vol.Required("target"): vol.Match(r"^(switch|light|input_boolean|script|button|input_button)\.[a-z0-9_]+$"),
            }], vol.Length(max=6)),
            vol.Optional("remote_keys"): vol.All([{
                vol.Required("label"): vol.All(str, vol.Length(max=5)),
                vol.Required("command"): vol.All(str, vol.Length(max=120)),
            }], vol.Length(max=3)),
        }], vol.Length(max=MAX_WIDGETS)),
    }], vol.Length(max=MAX_AREAS)),
}

PANEL_BACKUP_FORMAT = "smartway-panel"
PANEL_BACKUP_VERSION = 1
PANEL_BACKUP = vol.Schema({
    vol.Required("format"): PANEL_BACKUP_FORMAT,
    vol.Required("version"): PANEL_BACKUP_VERSION,
    vol.Required("source_panel"): PANEL_VALUE,
    vol.Required("settings"): {**DISPLAY_SETTINGS, **PANEL_BINDING},
    vol.Required("photos"): vol.All(
        {str: vol.All(str, vol.Length(min=PHOTO_BYTES * 4 // 3, max=PHOTO_BYTES * 4 // 3))},
        vol.Length(max=MAX_AREAS + 1),
    ),
})


@websocket_api.websocket_command({
    vol.Required("type"): f"{DOMAIN}/editor",
    PANEL_FIELD: PANEL_VALUE,
    **DISPLAY_SETTINGS,
    vol.Optional("area_photo"): {
        vol.Required("area"): str,
        vol.Required("pixels"): vol.All(str, vol.Length(max=PHOTO_BYTES * 4 // 3)),
    },
    vol.Optional("binding"): PANEL_BINDING,
})
@websocket_api.require_admin
@websocket_api.async_response
async def editor(hass, connection, msg):
    panel = selected_panel(hass, connection, msg)
    if panel is None:
        return
    async with panel.lock:
        if panel.removed:
            connection.send_error(msg["id"], "unknown_panel", "The selected panel was removed")
            return
        await edit_panel(hass, connection, msg, panel)


@websocket_api.websocket_command({
    vol.Required("type"): f"{DOMAIN}/panel_backup",
    PANEL_FIELD: PANEL_VALUE,
    vol.Exclusive("restore", "configuration_source"): PANEL_BACKUP,
    vol.Exclusive("copy_from", "configuration_source"): PANEL_VALUE,
})
@websocket_api.require_admin
@websocket_api.async_response
async def panel_backup(hass, connection, msg):
    panel = selected_panel(hass, connection, msg)
    if panel is None:
        return
    backup = msg.get("restore")
    if (source_id := msg.get("copy_from")) is not None:
        source = selected_panel(hass, connection, {**msg, "panel_id": source_id})
        if source is None:
            return
        if source is panel:
            connection.send_error(msg["id"], "same_panel", "Choose a different source panel.")
            return
        async with source.lock:
            if source.removed:
                connection.send_error(msg["id"], "unknown_panel", "The source panel was removed.")
                return
            backup = deepcopy(export_panel_configuration(source))
    async with panel.lock:
        if panel.removed:
            connection.send_error(msg["id"], "unknown_panel", "The selected panel was removed")
            return
        if backup is None:
            connection.send_result(msg["id"], export_panel_configuration(panel))
            return
        if panel.firmware.busy:
            connection.send_error(msg["id"], "panel_busy", "Wait for the firmware update to finish")
            return
        try:
            settings, photos = restore_backup(hass, backup)
        except ValueError as error:
            connection.send_error(msg["id"], "invalid_backup", str(error))
            return
        old_photos = panel.photos
        await panel.photo_store.async_save(photos)
        try:
            panel.save_options(settings)
        except Exception:
            await panel.photo_store.async_save(old_photos)
            raise
        panel.photos = photos
        panel.area = None
        panel.commands.clear()
        panel.climate_menu = None
        panel.scene_feedback = None
        panel.selected_scenes.clear()
        panel.listen()
        try:
            await panel.publish()
        except HomeAssistantError:
            # The next heartbeat will send the restored settings.
            pass
        connection.send_result(msg["id"])


def export_panel_configuration(panel):
    options = panel.options
    settings = {field.schema: options[field.schema] for field in DISPLAY_SETTINGS if field.schema in options}
    settings["pages"] = saved_pages(options)
    active_areas = {HOME_AREA, *(page["area"] for page in settings["pages"])}
    return {
        "format": PANEL_BACKUP_FORMAT,
        "version": PANEL_BACKUP_VERSION,
        "source_panel": panel.id,
        "settings": settings,
        "photos": {area: photo["pixels"] for area, photo in panel.photos.items() if area in active_areas},
    }


def restore_backup(hass, backup):
    """Validate the saved panel layout and rebuild photo IDs from their content."""
    settings = backup["settings"]
    pages = settings["pages"]
    areas = {page["area"] for page in pages}
    registry = area_registry.async_get(hass)
    if len(areas) != len(pages) or any(registry.async_get_area(area) is None for area in areas):
        raise ValueError("The backup references duplicate areas or areas missing from this Home Assistant.")
    saver = settings.get("screensaver", SCREENSAVER_DEFAULTS)
    off = settings.get("screen_off_seconds", 0)
    if saver["mode"] != "off" and off and saver["delay"] >= off:
        raise ValueError("The backup's screensaver must start before the screen turns off.")
    if not backup["photos"].keys() <= areas | {HOME_AREA}:
        raise ValueError("The backup contains a photo outside the saved panel layout.")
    photos = {}
    for area, encoded in backup["photos"].items():
        try:
            pixels = b64decode(encoded, validate=True)
        except ValueError as error:
            raise ValueError("The backup contains an invalid photo.") from error
        if len(pixels) != PHOTO_BYTES:
            raise ValueError("The backup contains a photo with invalid dimensions.")
        photos[area] = {"id": sha256(pixels).hexdigest()[:24], "pixels": encoded}
    return settings, photos


async def edit_panel(hass, connection, msg, panel):
    areas = sorted(area_registry.async_get(hass).async_list_areas(), key=lambda area: area.name)
    entities = entities_by_area(hass)
    registry = entity_registry.async_get(hass)
    scene_choices = []
    for state in sorted(hass.states.async_all("scene"), key=lambda state: state.name.casefold()):
        entry = registry.async_get(state.entity_id)
        if not entry or not entry.disabled:
            scene_choices.append({"id": entry.id if entry else state.entity_id, "name": state.name,
                                  "entity_id": state.entity_id,
                                  "managed": bool(entry and entry.platform == AREA_SCENES_DOMAIN)})
    binding = msg.get("binding")
    icons = hass.data.get(MDI_DATA, {})
    settings = msg.get("scenes_page", (binding or {}).get("scenes_page"))
    if settings is not None:
        previous = panel.options.get("scenes_page", {}).get("scenes", [])
        native = {scene["id"] for scene in scene_choices if not scene["managed"]}
        selected = {scene["entity"] for scene in settings["scenes"]}
        if (len(selected) != len(settings["scenes"])
            or not selected <= native | {scene["entity"] for scene in previous}
            or any(scene["icon"] and scene["icon"] not in icons for scene in settings["scenes"])):
            connection.send_error(msg["id"], "invalid_scenes",
                                  "Choose distinct Home Assistant scenes and valid MDI icons.")
            return
    if binding:
        pages = binding["pages"]
        area_ids = {area.id for area in areas}
        eligible = {entity["id"] for group in entities.values() for entity in group}
        if len({page["area"] for page in pages}) != len(pages):
            connection.send_error(msg["id"], "invalid_binding", "Each area can appear once")
            return
        for page in pages:
            assigned = {widget["entity"] for widget in page["widgets"]}
            if (page["area"] not in area_ids or not assigned <= eligible
                or len(assigned) != len(page["widgets"])):
                connection.send_error(msg["id"], "invalid_binding", "Choose distinct supported entities on each page")
                return
        saved = {page["area"]: page.get("scenes", []) for page in saved_pages(panel.options)}
        eligible_scenes = {scene["id"] for scene in scene_choices}
        for page in pages:
            previous = saved.get(page["area"], [])
            if "scenes" not in page:
                if previous:
                    page["scenes"] = previous
                continue
            selected = {scene["entity"] for scene in page["scenes"]}
            if (len(selected) != len(page["scenes"])
                or not selected <= eligible_scenes | {scene["entity"] for scene in previous}
                or any(scene["icon"] and scene["icon"] not in icons for scene in page["scenes"])):
                connection.send_error(msg["id"], "invalid_scenes",
                                      "Choose distinct Home Assistant scenes and valid MDI icons.")
                return
        panel.commands.clear()
        panel.climate_menu = None
        panel.save_options({**panel.options, "pages": pages})
        panel.listen()
        active_areas = {HOME_AREA, *(page["area"] for page in pages)}
        if panel.photos.keys() - active_areas:
            photos = {key: value for key, value in panel.photos.items() if key in active_areas}
            await panel.photo_store.async_save(photos)
            panel.photos = photos
        try:
            await panel.publish()
        except HomeAssistantError:
            # Persisted bindings are sent by the next heartbeat after MQTT recovers.
            pass
    if photo := msg.get("area_photo"):
        area = photo["area"]
        if area != HOME_AREA and area not in {page["area"] for page in saved_pages(panel.options)}:
            connection.send_error(msg["id"], "invalid_area", "Apply the area to the panel first")
            return
        try:
            pixels = b64decode(photo["pixels"], validate=True)
            if pixels and len(pixels) != PHOTO_BYTES:
                raise ValueError
        except (ValueError, TypeError):
            connection.send_error(msg["id"], "invalid_photo", "Invalid room photo")
            return
        photos = dict(panel.photos)
        if pixels:
            photos[area] = {"id": sha256(pixels).hexdigest()[:24], "pixels": photo["pixels"]}
        else:
            photos.pop(area, None)
        await panel.photo_store.async_save(photos)
        panel.photos = photos
        try:
            await panel.publish()
        except HomeAssistantError:
            pass
    panel_settings = {key: msg[key] for key in (
        "screen_off_seconds", "click_sound", "theme", "screensaver", "home_columns", "home_title", "motion_sensor"
    ) if key in msg}
    if settings is not None:
        panel_settings["scenes_page"] = settings
    if panel_settings:
        options = {**panel.options, **panel_settings}
        saver = options.get("screensaver", SCREENSAVER_DEFAULTS)
        screen_off = options.get("screen_off_seconds", 0)
        if saver["mode"] != "off" and screen_off and saver["delay"] >= screen_off:
            connection.send_error(msg["id"], "invalid_delay", "The screensaver must start before the screen turns off")
            return
        if "home_columns" in panel_settings and options["home_columns"] != panel.options.get("home_columns", 0):
            panel.area = None
            panel.commands.clear()
            panel.climate_menu = None
        if settings is not None and settings != panel.options.get("scenes_page"):
            panel.commands.clear()
        motion_changed = options.get("motion_sensor", "") != panel.options.get("motion_sensor", "")
        panel.save_options(options)
        if motion_changed:
            panel.listen()
        try:
            await panel.publish()
        except HomeAssistantError:
            pass
    connection.send_result(msg["id"], {
        "pages": saved_pages(panel.options),
        "layout_revision": layout_revision(saved_pages(panel.options), panel.options.get("scenes_page")),
        "scenes_page": panel.options.get("scenes_page", {"enabled": False, "scenes": []}),
        "max_page_scenes": MAX_PAGE_SCENES,
        "area_photos": [area for area in panel.photos if area != HOME_AREA],
        "home_title": panel.options.get("home_title", ""),
        "home_photo": HOME_AREA in panel.photos,
        "home_columns": panel.options.get("home_columns", 0),
        "home_supported": (panel.firmware.installed or 0) >= 45,
        "screen_off_seconds": panel.options.get("screen_off_seconds", 0),
        "click_sound": panel.options.get("click_sound", True),
        "motion_sensor": panel.options.get("motion_sensor", ""),
        "motion_sensors": [{"id": state.entity_id, "name": state.name}
                           for state in hass.states.async_all("binary_sensor")
                           if state.attributes.get("device_class") in ("motion", "occupancy", "presence")],
        "theme": panel.options.get("theme", "slate"),
        "screensaver": panel.options.get("screensaver", SCREENSAVER_DEFAULTS),
        "weather_entities": [{"id": state.entity_id, "name": state.name}
                             for state in hass.states.async_all("weather")],
        "max_widgets": MAX_WIDGETS,
        "max_scenes": MAX_SCENES,
        "scene_choices": scene_choices,
        "max_areas": MAX_AREAS,
        "areas": [{
            "id": area.id,
            "name": area.name,
            "entities": entities.get(area.id, []),
        } for area in areas],
        "unassigned_entities": entities.get(None, []),
    })

@websocket_api.websocket_command({vol.Required("type"): f"{DOMAIN}/panels"})
@websocket_api.require_admin
@websocket_api.async_response
async def list_panels(hass, connection, msg):
    panels = hass.data.get(DOMAIN)
    if panels is None:
        connection.send_error(msg["id"], "not_ready", "The panel integration is starting")
        return
    connection.send_result(msg["id"], [
        {"id": panel.id, "name": panel.name, "online": panel.firmware.online,
         "installed": panel.firmware.installed,
         "network": panel.firmware.network if panel.firmware.online else {},
         "ha_receiving": panel.firmware.ha_receiving if panel.firmware.online else None}
        for panel in sorted(panels.values(), key=lambda item: (item.id != LEGACY_ID, item.id))
    ])


@websocket_api.websocket_command({
    vol.Required("type"): f"{DOMAIN}/remove_panel",
    vol.Required("panel_id"): PANEL_VALUE,
    vol.Required("confirm"): vol.All(bool, vol.In([True])),
})
@websocket_api.require_admin
@websocket_api.async_response
async def remove_panel(hass, connection, msg):
    panel = selected_panel(hass, connection, msg)
    if panel is None:
        return
    async with panel.lock:
        if panel.removed:
            connection.send_error(msg["id"], "unknown_panel", "Panel was already removed")
            return
        if panel.firmware.busy:
            connection.send_error(msg["id"], "panel_busy", "Wait for the firmware update to finish")
            return
        panel.removed = True
        try:
            await panel.photo_store.async_remove()
        except (OSError, HomeAssistantError, asyncio.CancelledError):
            panel.removed = False
            raise
        options = dict(panel.entry.options) if panel.id != LEGACY_ID else {
            key: value for key, value in panel.entry.options.items() if key in PANEL_OPTION_KEYS
        }
        saved = dict(options.get("panels", {}))
        saved.pop(panel.id, None)
        options["panels"] = saved
        options["removed_panels"] = sorted(set(options.get("removed_panels", ())) | {panel.id})
        hass.config_entries.async_update_entry(panel.entry, options=options)
        panel.stop_listening()
        hass.data[DOMAIN].pop(panel.id)
        devices = device_registry.async_get(hass)
        if device := devices.async_get_device(identifiers={(DOMAIN, panel.id)}):
            entities = entity_registry.async_get(hass)
            for entity in entity_registry.async_entries_for_device(entities, device.id, include_disabled_entities=True):
                if entity.config_entry_id == panel.entry.entry_id:
                    entities.async_remove(entity.entity_id)
            devices.async_remove_device(device.id)
    connection.send_result(msg["id"])


async def async_setup(hass, config):
    hass.data[MDI_DATA] = await hass.async_add_executor_job(read_mdi_icons)
    hass.data[HOME_MDI_DATA] = await hass.async_add_executor_job(read_mdi_icons, "mdi_icons_48.json.gz")
    await hass.http.async_register_static_paths([
        StaticPathConfig(SCRIPT, str(Path(__file__).with_name("editor.js")), False)
    ])
    websocket_api.async_register_command(hass, list_panels)
    websocket_api.async_register_command(hass, remove_panel)
    websocket_api.async_register_command(hass, editor)
    websocket_api.async_register_command(hass, panel_backup)
    websocket_api.async_register_command(hass, start_update)
    websocket_api.async_register_command(hass, update_status)
    hass.http.register_view(FirmwareDownload(hass))
    cache = hass.data[CACHE_KEY] = FirmwareCache(hass, async_get_clientsession(hass))
    async_track_time_interval(hass, cache.check, timedelta(hours=6))
    hass.async_create_background_task(cache.check(), "SmartWay startup firmware check")
    return True

async def async_setup_entry(hass, entry):
    if not await mqtt.async_wait_for_mqtt_client(hass):
        raise ConfigEntryNotReady("Set up the Home Assistant MQTT integration first")
    panels = hass.data[DOMAIN] = {}
    discovery_lock = asyncio.Lock()

    def stop_listening():
        for panel in panels.values():
            panel.stop_listening()

    entry.async_on_unload(stop_listening)

    async def add_panel(panel_id):
        panel = Panel(hass, entry, panel_id)
        panel.photos = await panel.photo_store.async_load() or {}
        subscriptions = []
        try:
            for suffix, handler in (
                ("touch", panel.touch), ("ready", panel.ready), ("telemetry", panel.firmware.telemetry)
            ):
                subscriptions.append(await mqtt.async_subscribe(
                    hass, f"{panel.topic}/{suffix}", handler, qos=0
                ))
        except (Exception, asyncio.CancelledError):
            for unsubscribe in subscriptions:
                unsubscribe()
            raise
        panel.unsubscribe = subscriptions
        panel.unsubscribe.append(async_track_time_interval(hass, panel.changed, timedelta(seconds=2)))
        panel.listen()
        panels[panel_id] = panel
        return panel

    known_ids = set(entry.options.get("panels", {}))
    if entry.options.keys() - PANEL_OPTION_KEYS:
        known_ids.add(LEGACY_ID)
    for panel_id in sorted(known_ids):
        if PANEL_ID.fullmatch(panel_id):
            await add_panel(panel_id)
    await hass.config_entries.async_forward_entry_setups(entry, PLATFORMS)

    async def discover(message):
        _, panel_id, _ = message.topic.split("/")
        if not PANEL_ID.fullmatch(panel_id) or message.payload not in ("online", "offline"):
            return
        async with discovery_lock:
            if hass.data.get(DOMAIN) is not panels:
                return
            panel = panels.get(panel_id)
            if panel is None:
                removed = set(entry.options.get("removed_panels", ()))
                if message.payload != "online" or (message.retain and panel_id in removed):
                    return
                panel = await add_panel(panel_id)
                root = entry.options
                hass.config_entries.async_update_entry(entry, options={
                    **root, "panels": {**root.get("panels", {}), panel_id: {}},
                    "removed_panels": sorted(removed - {panel_id}),
                })
                async_dispatcher_send(hass, PANEL_ADDED, panel)
            panel.firmware.availability(message)

    entry.async_on_unload(await mqtt.async_subscribe(hass, "smartway/+/availability", discover, qos=1))
    await panel_custom.async_register_panel(
        hass, "smartway-esp32-panel", "smartway-esp32-panel",
        sidebar_title="SmartWay Panel", sidebar_icon="mdi:tablet-dashboard",
        module_url=f"{SCRIPT}?v=36", require_admin=True,
    )
    return True

async def async_unload_entry(hass, entry):
    if not await hass.config_entries.async_unload_platforms(entry, PLATFORMS):
        return False
    frontend.async_remove_panel(hass, "smartway-esp32-panel")
    hass.data.pop(DOMAIN, None)
    return True
