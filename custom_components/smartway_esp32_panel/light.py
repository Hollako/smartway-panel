"""The panel backlight as a dimmable Home Assistant light."""
import json

from homeassistant.components import mqtt
from homeassistant.components.light import ATTR_BRIGHTNESS, ColorMode, LightEntity

from .panel_entities import PanelTelemetryEntity, add_panel_entities

async def async_setup_entry(hass, entry, async_add_entities):
    add_panel_entities(hass, entry, async_add_entities, lambda panel: [PanelBacklight(panel)])

class PanelBacklight(PanelTelemetryEntity, LightEntity):
    _attr_name = "Display"
    _attr_icon = "mdi:tablet"
    _attr_color_mode = ColorMode.BRIGHTNESS
    _attr_supported_color_modes = {ColorMode.BRIGHTNESS}

    def __init__(self, panel):
        super().__init__(panel, "display")

    def apply_telemetry(self, data):
        on = data.get("on")
        brightness = data.get("brightness")
        if type(on) is not bool or type(brightness) is not int or not 0 <= brightness <= 255:
            return False
        self._attr_is_on = on
        self._attr_brightness = brightness if on else None
        return True

    async def _send(self, data):
        await mqtt.async_publish(self.hass, f"{self.topic}/display/set", json.dumps(data),
                                 qos=0, retain=False)

    async def async_turn_on(self, **kwargs):
        brightness = kwargs.get(ATTR_BRIGHTNESS)
        if brightness == 0:
            await self.async_turn_off()
            return
        data = {"on": True}
        if brightness is not None:
            data["brightness"] = brightness
        await self._send(data)

    async def async_turn_off(self, **kwargs):
        await self._send({"on": False})
