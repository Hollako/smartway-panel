# Proposed panel editor

## Area pages on the touchscreen

Each panel has an ordered list of pages. Each page represents one Home Assistant area. Panels can share an area and show different controls from it. Choose the startup area per panel and navigate between area pages on the touchscreen.

Within each area, show one tab per configured system. For example, an area with lights and curtains shows Lights and Curtains. Other tabs only appear once compatible widgets have been assigned. Keep area navigation separate from these tabs so switching systems never changes the current area.

In Panel Manager, select a panel, add an area page, then choose which entities from that area appear. Group the controls on that page by system, such as Lights, Curtains, AC, and Remotes. Hide empty groups. Let the page scroll when the controls exceed the 480 × 480 display. Keep the area navigation visible while scrolling.

| System | Widgets |
|---|---|
| Lights | Multiple on/off controls and brightness where supported |
| Curtains | Open, close, stop, and position where supported |
| AC | Temperature, setpoint, mode, and fan controls where supported |
| Remotes | A future widget with individually configured buttons mapped to HA actions |

Home Assistant owns the action mapping and sends the current state for each widget. The panel renders the layout locally. Remotes may expose actions without state feedback, so their buttons should avoid showing a persistent on/off state unless HA supplies one.

The first upgrade should move the existing Entrance light and label into its area page, add a second light alongside it, and verify navigation to a second area page. Use that same page model for curtains, AC, and remotes as their widgets are added.

## Firmware updates from Panel Manager

Panel Manager should deliver a release signed by SmartWay. The panel should verify the signature and hardware target before switching partitions. Keep the signing key out of the share and firmware. Embed the verification key on the panel, then migrate the existing units through the current local OTA flow.

The panel should show a full-screen percentage during download and write, reboot after verification, and accept the trial image after its startup checks pass. A failed trial should roll back. Hold the area title to open the local maintenance menu for network recovery and manual updates.

## To do later

- [ ] Add an optional Bluetooth LE proxy for Home Assistant. Allow each panel to be enabled independently and measure memory use, Ethernet stability and touch response.
- [ ] Add opt-in room presence detection using registered BLE tags. Compare signal strength across panels and filter brief fluctuations before changing rooms.
- [ ] Verify the scrolling light-widget list on the Entrance hardware, including adding and removing widgets from Panel Manager.
- [ ] Extend the widget layout to several area pages and add curtains, AC, and remote controls.
- [ ] Discover SmartWay panels over MQTT. Show newly discovered panels as pending in Home Assistant. Let an administrator approve each panel before assigning its areas and widgets.
- [ ] Add the SmartWay logo to the Supervisor App using the existing SmartWay Systems artwork in `firmware/smartway.png`.
- [ ] Design a separate App icon based on the Portworld panel's square front and dark bezel. Use the [supplied hardware photo](ha/references/portworld-panel-icon-reference.png) as a private design reference. Ship the finished icon with the App package.

This is a design proposal. The current firmware supports one button. Prove that flow before starting the editor.

## Where to make changes

| Interface | Responsibilities |
|---|---|
| Home Assistant dashboard in the phone app or browser | Manage all panels, pages, startup page, widgets and entity bindings. Preview changes and apply to one panel. |
| Touchscreen | First boot, network recovery, everyday controls, brightness and update confirmation. |
| Temporary device WebUI | Local maintenance and firmware upload. A future settings page could show the applied layout version and link back to the HA editor. |

Start with a SmartWay custom integration in Home Assistant. Use its options form for the first entity picker and label. Add a dashboard card for layout previews and rearranging widgets later. Require admin permissions for publishing layouts. Keep one saved configuration per panel in HA. Avoid a second independent layout editor.

## First HA-controlled widget

The installed direct keypad build is a test baseline only. The target firmware never talks to a relay topic. MQTT carries messages between SmartWay and HA. HA owns the mapping, actions and reported state.

1. In HA select panel `entrance`, page Home, widget `spots`, light entity and optional label. Default to the entity friendly name. Keep the entity registry entry ID when available so renaming an entity need not break the binding.
2. Subscribe to the selected entity's state in HA and send its current value on binding, reconnect and HA startup. Disable control on unknown, unavailable or expired state.
3. Send a touch as a request for an explicit on or off state. After validating the session and revision, HA resolves the widget and calls light.turn_on or light.turn_off. Only HA state updates change the displayed switch. If no confirmation arrives, expire the pending indication and resync.
4. Rebind the same widget to a second HA light. Remove the old listener, invalidate pending requests and refresh the label and state. Verify that the previous light no longer affects the widget, including after restarting HA and reconnecting Wi-Fi.

## Portworld reuse

Reviewed portworld-solu/YC-SM43P-ESP32-S3-homeassistant at 4ec772285bb89dae4a3a8cf6c3e2c1d88e487e6d. Adapt the LVGL rendering in main/hub_ui/pages/hub_room_ui.c and type definitions in components/hub_core/include/hub_model.h. Replace local toggle and level mutations with requests to HA. Map supported features as well as domain, so on/off-only lights never receive brightness commands. Keep the vendor's fixed room list out of the layout protocol.

Use the availability and discovery patterns in components/cloud_wifi/src/wifi_ha_mqtt_client.c for panel-owned features such as temperature. Never publish a second HA light for an existing light. The older ha/entrance.yaml package uses text helpers and polling. Leave it disabled when using the integration to prevent duplicate command handlers.

## Example workflow

Select Salon → Pages → Lights → Add widget → Dimmable light → select a supported HA light → set label and position → preview at 480 × 480 → Apply. Choose Lights as the startup page. The editor should show Applied only after the panel confirms the new revision.

| Panel | Startup | Page | Example widgets |
|---|---|---|---|
| Entrance | Home | Home | Spots toggle, Indirect toggle, All Off action with confirmation |
| Salon | Lights | Lights | Ceiling dimmer, reading lamp |
| Salon | Lights | AC | Temperature, setpoint and mode |
| Salon | Lights | Curtains | Open, stop, close and position if supported |

## Widget library

Implement LVGL renderers in firmware. Advertise the installed widget types and versions to HA. Filter the widget picker by those capabilities and the entity picker by supported features. Start with a light toggle, then add action buttons, dimmers, readouts, covers and climate controls. Adding a new renderer may require OTA. Changing the label, binding or page of an installed widget should never require a rebuild.

## Applying a layout

1. HA validates page IDs, bounds, overlapping widgets, selected startup page and entity capabilities. Keep entity IDs and allowed service calls in HA.
2. Publish a versioned layout with stable widget IDs to the selected panel. Exclude credentials. Keep live state and commands separate.
3. Validate on the panel, store the last good layout locally and acknowledge its revision. Reject unsupported layouts with an explanation and keep the prior layout.
4. On reboot show the cached startup page with controls disabled until fresh state arrives. Bind non-retained commands to a current layout revision and short-lived session. Reject stale, repeated and unmapped commands.
5. Offer copy-page and duplicate-panel-layout actions. Require review of entity bindings before publishing a copy.

## Later area-based setup

Let the user assign one or more HA areas to a panel room. Resolve eligible entities from HA, including device area inheritance and entity overrides. Send the selected list and capabilities to the panel. The panel should use predictable grid placement and pagination for 480 × 480, preserving manual ordering and hidden items. Preview before applying new or removed controls.
