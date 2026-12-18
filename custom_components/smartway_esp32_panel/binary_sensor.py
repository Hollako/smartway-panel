"""MQTT connectivity and Home Assistant layout feedback for SmartWay panels."""

from homeassistant.components import mqtt
from homeassistant.components.binary_sensor import BinarySensorDeviceClass, BinarySensorEntity
from homeassistant.core import callback

from .panel_entities import PanelEntity, PanelTelemetryEntity, add_panel_entities


async def async_setup_entry(hass, entry, async_add_entities):
    add_panel_entities(hass, entry, async_add_entities,
                       lambda panel: [PanelMQTTConnection(panel), PanelHAData(panel)])


class PanelMQTTConnection(PanelEntity, BinarySensorEntity):
    _attr_device_class = BinarySensorDeviceClass.CONNECTIVITY
    _attr_name = "MQTT connection"

    def __init__(self, panel):
        super().__init__(panel, "mqtt_connection")

    async def async_added_to_hass(self):
        await super().async_added_to_hass()
        self.async_on_remove(await mqtt.async_subscribe(
            self.hass, f"{self.topic}/availability", self._availability, qos=1
        ))

    @callback
    def _availability(self, message):
        if message.payload in ("online", "offline"):
            self._attr_is_on = message.payload == "online"
            self.async_write_ha_state()


class PanelHAData(PanelTelemetryEntity, BinarySensorEntity):
    _attr_device_class = BinarySensorDeviceClass.CONNECTIVITY
    _attr_name = "Receiving Home Assistant data"

    def __init__(self, panel):
        super().__init__(panel, "ha_data")

    def apply_telemetry(self, data):
        receiving = data.get("ha_receiving")
        if isinstance(receiving, bool):
            self._attr_is_on = receiving
            return True
        return False
