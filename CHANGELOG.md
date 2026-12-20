# Development history

## Gen 1 firmware v1.0.85 and Home Assistant integration 0.34.0

- Start SmartWay directly. Keep the Portworld widget styles, fonts, icons, display, touch, backlight, sound and AHT20 sampling. Remove the demo home screen, navigation, clock, GUI queue, demo temperature storage, periodic heap logger and unused Bluetooth and serial services.
- Keep Wi-Fi setup scans and reconnection. Drop vendor background scans and time updates. SmartWay uses Home Assistant time. RS485 and Modbus sources remain in the SDK for future builds.
- Sequence 86 uses the existing OTA layout. New USB installs include only the widget icon directory in SPIFFS. OTA leaves existing storage and settings in place.
- Integration 0.34.0 is a version bump. Install the firmware from the Firmware tab to apply the runtime changes.

## Gen 1 firmware v1.0.84

- Disable automatic RS485 polling before the vendor bridge starts. The RS485 driver, Modbus RTU library and CH390 frame synchronization remain available. Bluetooth stays disabled.
- Install firmware sequence 85 through the Firmware tab in Home Assistant integration 0.33.0. No integration update is required for users already on 0.33.0.

## Home Assistant integration 0.33.0

- Home Assistant checks GitHub for signed Gen 1 firmware at startup, every six hours and on demand from the Firmware tab.
- The integration verifies the signature, application identity, sequence, size and SHA-256 before replacing the cached release. Installation still requires **Update Panel**.

## Gen 1 firmware v1.0.83 and Home Assistant integration 0.32.0

- Gen 1 now waits for complete CH390 Ethernet frames before starting RS485 bursts. This prevents a pause between the transmit buffer write and the send request.
- Firmware sequence 84 removes the temporary USB logger. The Ethernet fix was tested on hardware in earlier builds. Intermittent ping loss remains under investigation.
- The integration version advances to 0.32.0. Its behavior is unchanged. Install the signed firmware separately through the Firmware tab.

## Board bring-up and first firmware

- Identified the development unit as the Portworld YC-SM43P Gen 1 wiring variant using the factory CH390 startup log and the vendor pinout. The initial Gen 2 target was provisional. The second panel and exact PCB silkscreen remain unverified.
- Pinned the Gen 1 vendor SDK at `d0348b59e977b9518322c26294f5607b53dba442`. Established the Windows ESP-IDF 5.5.3 and LVGL 8.4 build, including the GNU archive workaround, and installed the SmartWay application over USB. [Gen 1 SDK](https://github.com/portworld-solu/YC-SM43P-ESP32-S3-01)
- Added the SmartWay startup logo, local LVGL dashboard, Wi-Fi scan, on-screen setup keyboard, and saved network settings. The development panel uses the vendor display, touch, backlight and board support.
- Proved the first light control with direct Tasmota MQTT. The current firmware and integration use Home Assistant entities and services, so the configured devices can use any HA-supported protocol.

## Home Assistant and panel configuration

- Built the **SmartWay ESP32 Panel** Supervisor App and companion integration. The App opens the integration's configuration editor through one sidebar entry. Installation of the App and custom integration is separate.
- Added a panel workspace with **Configuration**, **Display**, and **Firmware** tabs. Assign several HA areas, mark the startup area, choose an area to edit, then configure widgets by type. The editor defaults to entities in that area and can show entities assigned elsewhere or unassigned.
- Added widget ordering, labels, responsive equal-width cards, inline add and remove controls, startup stars, and optional area title photos. **Apply to Panel** enables after a change. HA tracks acknowledgment of the applied layout separately from saving it.
- Added MQTT availability and telemetry, including whether the panel is receiving fresh layouts. HA supplies live entity state. Reconnection uses current state and control commands are sent as unretained events.

## Widgets and display

- Adapted Portworld's card styling for a local widget library, with theme-specific backgrounds, no left accent bars, full light card highlights, and icon-based navigation. Added Slate, Graphite, and Warm themes and support for HA MDI icons.
- Added equal-height on/off and dimmable light cards, with a compact brightness slider. Up to three on/off cards or two dimmers fit per row, and compatible widths can share a row. Switches and fans share a tab in the App and on the panel.
- Added compact cover controls with position when supported, direct climate mode and fan selection, target temperature, room temperature and humidity, swing and presets when available, and configurable extra controls mapped to HA entities. Added remote buttons and a media card for supported playback controls and current track information.
- Added display dimming and on/off as a HA light, onboard AHT20 temperature and humidity as HA sensors, a screen-off timer, and optional touch feedback. Added digital and analog idle clocks, 12/24-hour formatting, and optional HA weather. Audible click feedback and using the panel itself as a media player remain unverified.

## Firmware delivery

- Added signed OTA from HA with an offline check, installed and staged version display, download progress, automatic reboot, boot verification and rollback. The manual local uploader and USB path remain available for maintenance.
- Release 40 was installed by USB after Wi-Fi OTA failed under internal-memory pressure. Release 41 reused an existing task stack for the updater. The user confirmed the next upgrade to release 42 worked from HA.
- Release 43 added live OTA progress reporting. The user confirmed progress was visible in HA. The Firmware tab now hides the progress bar after verification and keeps the result message visible.
- Release 44 made bold Montserrat the default for widget text. The user tried the release on the panel and approved the appearance.

## Follow-up

- Panel auto-discovery, registering additional panels through the editor, and the Supervisor App artwork remain on the list. The current integration is configured for one development panel.
- See the [Home Assistant guide](ha/SMARTWAY-ESP32-PANEL.md) for installation and release staging, and the [README](README.md) for build and board details.
