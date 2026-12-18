"""State and availability for the hardware entities on SmartWay panels."""
import json

from homeassistant.components import mqtt
from homeassistant.core import callback
from homeassistant.helpers.device_registry import DeviceInfo
from homeassistant.helpers.dispatcher import async_dispatcher_connect
from homeassistant.helpers.entity import Entity
from homeassistant.helpers.event import async_call_later

from .panels import DOMAIN, PANEL_ADDED


def add_panel_entities(hass, entry, async_add_entities, create_entities):
    @callback
    def add(panel):
        async_add_entities(create_entities(panel))

    entry.async_on_unload(async_dispatcher_connect(hass, PANEL_ADDED, add))
    for panel in hass.data[DOMAIN].values():
        add(panel)


class PanelEntity(Entity):
    _attr_has_entity_name = True
    _attr_should_poll = False

    def __init__(self, panel, key):
        self.topic = panel.topic
        self._attr_unique_id = f"{panel.id}_{key}"
        self._attr_device_info = DeviceInfo(
            identifiers={(DOMAIN, panel.id)},
            name=panel.name,
            manufacturer="Portworld",
            model="YC-SM43P",
        )


class PanelTelemetryEntity(PanelEntity):
    _attr_available = False
    _expiry = None

    async def async_added_to_hass(self):
        await super().async_added_to_hass()
        self.async_on_remove(await mqtt.async_subscribe(self.hass, f"{self.topic}/telemetry", self._telemetry))
        self.async_on_remove(self._cancel_expiry)

    def _cancel_expiry(self):
        if self._expiry:
            self._expiry()
            self._expiry = None

    @callback
    def _telemetry(self, message):
        if message.retain:
            return
        try:
            update = json.loads(message.payload)
        except (TypeError, ValueError):
            return
        if not isinstance(update, dict):
            return
        self._cancel_expiry()
        self._attr_available = self.apply_telemetry(update)
        self._expiry = async_call_later(self.hass, 18, self._expired)
        self.async_write_ha_state()

    @callback
    def _expired(self, now):
        self._expiry = None
        self._attr_available = False
        self.async_write_ha_state()
