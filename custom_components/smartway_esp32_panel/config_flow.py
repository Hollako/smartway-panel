"""Install the SmartWay panel integration."""
from homeassistant import config_entries

from .panels import LEGACY_ID

class SmartWayConfigFlow(config_entries.ConfigFlow, domain="smartway_esp32_panel"):
    VERSION = 1

    async def async_step_user(self, user_input=None):
        await self.async_set_unique_id(LEGACY_ID)
        self._abort_if_unique_id_configured()
        if user_input is not None:
            return self.async_create_entry(title="SmartWay Panels", data={})
        return self.async_show_form(step_id="user")
