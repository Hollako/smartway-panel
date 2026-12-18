"""The panel's onboard AHT20 readings."""
from math import isfinite

from homeassistant.components.sensor import SensorDeviceClass, SensorEntity, SensorStateClass
from homeassistant.const import PERCENTAGE, UnitOfTemperature

from .panel_entities import PanelTelemetryEntity, add_panel_entities

async def async_setup_entry(hass, entry, async_add_entities):
    add_panel_entities(hass, entry, async_add_entities, lambda panel: [
        EnvironmentReading(panel, "temperature", "Temperature", SensorDeviceClass.TEMPERATURE,
                           UnitOfTemperature.CELSIUS, -40, 85),
        EnvironmentReading(panel, "humidity", "Humidity", SensorDeviceClass.HUMIDITY, PERCENTAGE, 0, 100),
    ])

class EnvironmentReading(PanelTelemetryEntity, SensorEntity):
    _attr_state_class = SensorStateClass.MEASUREMENT

    def __init__(self, panel, key, name, device_class, unit, minimum, maximum):
        super().__init__(panel, key)
        self.key = key
        self.minimum = minimum
        self.maximum = maximum
        self._attr_name = name
        self._attr_device_class = device_class
        self._attr_native_unit_of_measurement = unit

    def apply_telemetry(self, data):
        value = data.get(self.key)
        valid = type(value) in (int, float) and isfinite(value) and self.minimum <= value <= self.maximum
        self._attr_native_value = value if valid else None
        return valid
