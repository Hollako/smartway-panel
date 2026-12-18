"""Shared MQTT and WebSocket identifiers for SmartWay panels."""
import re

import voluptuous as vol

DOMAIN = "smartway_esp32_panel"
LEGACY_ID = "entrance"
PANEL_ID = re.compile(r"[a-z0-9_]{1,24}")
PANEL_ADDED = f"{DOMAIN}_panel_added"
PANEL_FIELD = vol.Optional("panel_id", default=LEGACY_ID)
PANEL_VALUE = vol.Match(r"^[a-z0-9_]{1,24}\Z")


def selected_panel(hass, connection, message):
    panels = hass.data.get(DOMAIN)
    if panels is None:
        connection.send_error(message["id"], "not_ready", "The panel integration is starting")
    elif (panel := panels.get(message["panel_id"])) is not None:
        return panel
    else:
        connection.send_error(message["id"], "unknown_panel", "The selected panel has not been discovered")
