# SmartWay Panel

Connect SmartWay ESP32 touch panels to Home Assistant over MQTT. The integration discovers panels and provides one **SmartWay Panel** sidebar entry for configuring areas, widgets, scenes, display settings, and firmware updates.

<!-- ha-marketplace:exclude-start -->
## Install from Marketplace

1. On Home Assistant 2026.11 or newer, open **Settings → Marketplace → Add from link**.
2. Enter `Hollako/smartway-panel` and select **Add**. Connect GitHub if prompted.
3. Open **SmartWay Panel**, select **Install**, and restart Home Assistant when prompted.
<!-- ha-marketplace:exclude-end -->

## Set up

1. Configure Home Assistant's [MQTT integration](https://www.home-assistant.io/integrations/mqtt/) and connect your SmartWay panels to the same broker. Give each panel its own ID.
2. On a fresh installation, go to **Settings → Devices & services → Add integration** and choose **SmartWay ESP32 Panel**.
3. Open **SmartWay Panel** in the sidebar, select a panel, and apply its configuration.

If you already use the manually installed integration, use your existing integration entry after the restart. If the older Supervisor app also shows **SmartWay Panel Manager**, turn off **Show in sidebar** in that app's settings to leave one entry.

## Firmware and lighting scenes

A Gen 1 panel with vendor firmware needs to be flashed over USB using the [Gen 1 installer and checksum](FIRMWARE.md#first-time-usb-install-on-a-gen-1-panel). This repository also contains the [firmware source](firmware/) and [firmware build instructions](FIRMWARE.md).

Starting with integration 0.33.0, Home Assistant checks GitHub at startup and every six hours. It downloads and verifies Gen 1 firmware once for all panels. Only Home Assistant needs access to `raw.githubusercontent.com`. If a check fails, the previous verified download remains available.

Open **SmartWay Panel**, select a panel and open **Firmware**. Use **Check for updates** to check immediately. Select **Update Panel** to install the verified release on that panel. Keep it powered until the tab confirms the installed version. The panel needs to reach the local Home Assistant HTTP listener. Marketplace integration updates remain separate.

The optional [Area Lighting Scenes integration](https://github.com/Hollako/area-lighting-scenes) adds shared lighting presets to area pages. You can also configure native Home Assistant scenes from the **Display** tab.

## Back up or replace a panel

Home Assistant stores panel settings and photos by panel ID. If a panel fails, leave its entry in SmartWay Panel. Flash a compatible replacement if needed, enter the same panel ID, and connect it to the same MQTT broker. Home Assistant sends the saved layout when the replacement connects.

For a replacement with a different ID, open the original panel in **SmartWay Panel → Display** and select **Download backup**. Connect the replacement so it appears in SmartWay Panel, select it, and choose **Restore backup**. Confirm that you want to replace its saved settings and photos. The file includes the saved area and widget bindings, scene assignments, display settings, and Home and area photos. Area and entity references belong to the Home Assistant installation that created the backup.
