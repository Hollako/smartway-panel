const WIDGET_TYPES = {
  light: { title: "Lights", singular: "light" },
  switch: { title: "Switches & Fans", singular: "switch or fan" },
  cover: { title: "Curtains & covers", singular: "cover" },
  climate: { title: "Climate", singular: "climate entity" },
  remote: { title: "Remotes", singular: "remote" },
  media_player: { title: "Media", singular: "media player" },
};
const AC_MODE_FIELDS = [
  ["hvac_modes", "Modes on card"], ["fan_modes", "Fan speeds on card"],
  ["swing_modes", "Swing modes"], ["swing_horizontal_modes", "Horizontal swing modes"],
  ["preset_modes", "Presets (such as Turbo or Eco)"],
];
const AC_BUTTON_DOMAINS = new Set(["switch", "light", "input_boolean", "script", "button", "input_button"]);

function widgetTabForDomain(domain) {
  return domain === "fan" ? "switch" : domain;
}

function addEntitySearch(select) {
  const previous = select.previousElementSibling;
  if (previous?.matches("[data-entity-picker]")) previous.remove();
  const picker = document.createElement("div");
  picker.dataset.entityPicker = "";
  picker.innerHTML = `<button type="button" data-entity-trigger aria-expanded="false"></button>
    <div data-entity-menu hidden>
      <input type="search" aria-label="Search name or entity ID" placeholder="Search name or entity ID">
      <div data-entity-options></div>
    </div>`;
  const trigger = picker.querySelector("[data-entity-trigger]");
  const menu = picker.querySelector("[data-entity-menu]");
  const search = picker.querySelector("input");
  const list = picker.querySelector("[data-entity-options]");
  const sync = () => {
    trigger.textContent = select.selectedOptions[0]?.text || "Select an entity";
    trigger.disabled = select.disabled;
  };
  const close = (focus = false) => {
    menu.hidden = true;
    trigger.setAttribute("aria-expanded", "false");
    if (focus) trigger.focus();
  };
  const render = () => {
    const query = search.value.trim().toLowerCase();
    const matches = [...select.options].filter(option =>
      !option.disabled && `${option.text} ${option.dataset.entityId ?? option.value}`.toLowerCase().includes(query));
    list.replaceChildren();
    if (!matches.length) list.textContent = "No matching entities";
    for (const option of matches) {
      const choice = document.createElement("button");
      choice.type = "button";
      choice.textContent = option.text;
      choice.setAttribute("aria-current", String(option.value === select.value));
      choice.onclick = () => {
        const changed = select.value !== option.value;
        select.value = option.value;
        sync();
        close(true);
        if (changed) select.dispatchEvent(new Event("change", {bubbles: true}));
      };
      list.append(choice);
    }
  };
  trigger.onclick = () => {
    if (!menu.hidden) return close(true);
    search.value = "";
    render();
    menu.hidden = false;
    trigger.setAttribute("aria-expanded", "true");
    search.focus();
  };
  search.oninput = render;
  search.onkeydown = event => {
    if (event.key === "ArrowDown") {
      event.preventDefault();
      list.querySelector("button")?.focus();
    }
  };
  picker.onkeydown = event => {
    if (event.key === "Escape" && !menu.hidden) {
      event.stopPropagation();
      close(true);
    }
  };
  picker.onfocusout = event => {
    if (!picker.contains(event.relatedTarget)) close();
  };
  select.hidden = true;
  select.before(picker);
  select.onfocus = () => trigger.focus();
  const observer = new MutationObserver(() => {
    if (!picker.isConnected) return observer.disconnect();
    sync();
    if (select.disabled) close();
  });
  observer.observe(select, {attributes: true, attributeFilter: ["disabled"]});
  sync();
  return trigger;
}

class SmartWayPanelEditor extends HTMLElement {
  set hass(hass) {
    this.homeAssistant = hass;
    if (!this.root) this.mount();
    this.updateStates();
  }

  mount() {
    this.innerHTML = `
      <style>
        smartway-esp32-panel main { max-width: 1160px; margin: 24px auto; padding: 0 clamp(16px, 4vw, 40px); }
        smartway-esp32-panel h1 { margin: 0 0 24px; font-size: clamp(1.6rem, 4vw, 2rem); line-height: 1.15; }
        smartway-esp32-panel [data-workspace] {
          display: grid; grid-template-columns: minmax(150px, 196px) minmax(0, 1fr); gap: 28px;
        }
        smartway-esp32-panel [data-panel-sidebar] { border-inline-end: 1px solid var(--divider-color); padding-inline-end: 16px; }
        smartway-esp32-panel [data-panel-sidebar] h2 { margin: 0 0 12px; font-size: 1rem; }
        smartway-esp32-panel [data-panel-list] { display: grid; gap: 6px; }
        smartway-esp32-panel [data-panel-list] button {
          width: 100%; text-align: start; overflow-wrap: anywhere; padding: 10px 12px;
        }
        smartway-esp32-panel [data-panel-list] button[aria-current="true"] {
          background: var(--secondary-background-color); border-color: var(--primary-color); font-weight: 600;
        }
        smartway-esp32-panel [data-display-heading] {
          display: flex; align-items: center; justify-content: space-between; gap: 12px;
        }
        smartway-esp32-panel button[data-remove-panel] {
          width: 44px; height: 44px; padding: 0; font-size: 24px; font-weight: 700;
          color: var(--error-color, #db4437); border: 1px solid currentColor;
        }
        smartway-esp32-panel section { margin-block: 20px; }
        smartway-esp32-panel label, smartway-esp32-panel fieldset { display: grid; gap: 8px; }
        smartway-esp32-panel label { min-width: 0; }
        smartway-esp32-panel select, smartway-esp32-panel input, smartway-esp32-panel button {
          font: inherit; color: var(--primary-text-color); background: var(--card-background-color);
          border: 1px solid var(--divider-color); border-radius: 8px; padding: 10px;
        }
        smartway-esp32-panel select, smartway-esp32-panel input { width: 100%; box-sizing: border-box; }
        smartway-esp32-panel button:disabled { opacity: .5; }
        smartway-esp32-panel button[aria-selected="true"], smartway-esp32-panel button[aria-pressed="true"] {
          font-weight: 700; outline: 2px solid var(--primary-color);
        }
        smartway-esp32-panel [data-grid] { display: grid; grid-template-columns: repeat(auto-fill, minmax(min(100%, 250px), 1fr)); gap: 12px; }
        smartway-esp32-panel [data-grid] > fieldset { position: relative; margin: 0; box-sizing: border-box; }
        smartway-esp32-panel [data-grid] > fieldset > legend { max-width: calc(100% - 44px); overflow-wrap: anywhere; }
        smartway-esp32-panel [data-grid] > p { grid-column: 1 / -1; margin-block: 0; }
        smartway-esp32-panel [data-grid] [data-add-widget] { align-self: center; justify-self: start; }
        smartway-esp32-panel [data-grid] [data-remove-widget] {
          position: absolute; inset: 0 4px auto auto; display: grid; place-items: center;
          height: 36px; width: 36px; background: transparent; border: 0; font-size: 1.8rem; line-height: 1;
        }
        smartway-esp32-panel fieldset { min-width: 0; padding: 14px; border: 1px solid var(--divider-color); border-radius: 8px; }
        smartway-esp32-panel [data-actions], smartway-esp32-panel [role="tablist"] {
          display: flex; flex-wrap: wrap; gap: 8px; margin-block: 12px;
        }
        smartway-esp32-panel [data-panel-toolbar] {
          display: flex; align-items: center; justify-content: space-between; flex-wrap: wrap;
          gap: 8px; padding-bottom: 6px; border-bottom: 1px solid var(--divider-color);
        }
        smartway-esp32-panel [data-panel-toolbar] [data-panel-tabs] { margin: 0; }
        smartway-esp32-panel [data-panel-toolbar] [data-apply] {
          margin-inline-start: auto; background: #167043; border-color: #167043; color: #fff; font-weight: 600;
        }
        smartway-esp32-panel [data-config-status]:empty { display: none; }
        smartway-esp32-panel [data-panel-tabs] button { border: 0; background: transparent; padding: 10px 14px; }
        smartway-esp32-panel [data-firmware-update] {
          margin-inline-start: 5px; padding-inline: 4px; border-radius: 4px;
          color: var(--success-color, #4caf50); border: 1px solid currentColor; font-weight: 700;
        }
        smartway-esp32-panel [data-panel-tabs] button[aria-selected="true"] {
          background: var(--primary-text-color); color: var(--primary-background-color); outline: 0;
        }
        smartway-esp32-panel [data-panel-tabs] button:focus-visible,
        smartway-esp32-panel [data-panel-sidebar] a:focus-visible { outline: 2px solid var(--primary-color); outline-offset: 2px; }
        smartway-esp32-panel [data-display-fields] {
          display: grid; grid-template-columns: repeat(auto-fit, minmax(min(100%, 185px), 1fr));
          gap: 16px; align-items: end;
        }
        smartway-esp32-panel [data-motion-row] { grid-column: 1 / -1; }
        smartway-esp32-panel [data-display-card] {
          margin-block: 12px; padding: 16px; min-width: 0;
          border: 1px solid var(--divider-color, #555); border-radius: 12px;
          background: var(--card-background-color, var(--primary-background-color));
        }
        smartway-esp32-panel [data-display-card] h3 { margin: 0 0 12px; }
        smartway-esp32-panel [data-display-card] p { margin: 8px 0 0; }
        smartway-esp32-panel [data-display-card] p:empty { display: none; }
        smartway-esp32-panel [data-display-card] > [data-actions] { margin-top: 12px; }
        smartway-esp32-panel [data-entity-picker] { position: relative; min-width: 0; }
        smartway-esp32-panel [data-entity-trigger] {
          width: 100%; text-align: start; overflow: hidden; text-overflow: ellipsis; white-space: nowrap;
        }
        smartway-esp32-panel [data-entity-trigger]::after { content: "▾"; float: inline-end; margin-inline-start: 8px; }
        smartway-esp32-panel [data-entity-menu] {
          position: absolute; inset-inline: 0; top: calc(100% + 4px); z-index: 5;
          padding: 8px; background: var(--card-background-color, #242424);
          border: 1px solid var(--divider-color); border-radius: 8px; box-shadow: 0 4px 12px #0005;
        }
        smartway-esp32-panel [data-entity-menu] input { width: 100%; box-sizing: border-box; margin-bottom: 6px; }
        smartway-esp32-panel [data-entity-options] { max-height: 220px; overflow: auto; }
        smartway-esp32-panel [data-entity-options] button { width: 100%; text-align: start; }
        smartway-esp32-panel [data-entity-options] button[aria-current="true"] { border-color: var(--primary-color); }
        @media (max-width: 640px) {
          smartway-esp32-panel [data-workspace] { grid-template-columns: minmax(0, 1fr); gap: 18px; }
          smartway-esp32-panel [data-panel-sidebar] { border-inline-end: 0; padding-inline-end: 0; }
          smartway-esp32-panel [data-panel-sidebar] a { width: fit-content; }
        }
        smartway-esp32-panel [data-area-bar], smartway-esp32-panel [data-pages] {
          display: flex; flex-wrap: wrap; gap: 8px; align-items: center;
        }
        smartway-esp32-panel [data-area-add], smartway-esp32-panel [data-room-actions] {
          display: inline-flex; align-items: center; gap: 4px; max-width: 100%;
        }
        smartway-esp32-panel [data-room-heading] { display: flex; align-items: center; justify-content: space-between; gap: 12px; }
        smartway-esp32-panel [data-room-heading] h2 { margin: 0; min-width: 0; overflow-wrap: anywhere; }
        smartway-esp32-panel [data-room-actions] { flex: none; }
        smartway-esp32-panel [data-area-icon] {
          flex: 0 0 40px; width: 40px; min-height: 40px; padding: 0; font-size: 1.25rem;
        }
        smartway-esp32-panel [data-area-icon="add"] { background: #167043; color: #fff; }
        smartway-esp32-panel [data-room-actions] [data-area-icon] {
          display: grid; place-items: center; width: 44px; height: 44px; flex-basis: 44px;
          background: transparent; border: 0; font-size: 2rem; line-height: 1;
        }
        smartway-esp32-panel [data-area-icon="remove"] { color: #f87171; }
        smartway-esp32-panel [data-area-icon="favorite"] { color: var(--secondary-text-color, #9ca3af); }
        smartway-esp32-panel [data-area-icon="favorite"][aria-pressed="true"] { color: #f5c451; outline: 0; }
        smartway-esp32-panel [data-area-photo] [data-actions] { align-items: end; }
        smartway-esp32-panel [data-photo-status] { align-self: end; padding-block: 10px; }
        smartway-esp32-panel [data-area-icon]:focus-visible { outline: 2px solid var(--primary-color); outline-offset: 2px; }
        smartway-esp32-panel [hidden] { display: none !important; }
        smartway-esp32-panel [data-climate-choices] { display: flex; flex-wrap: wrap; gap: 8px 14px; }
        smartway-esp32-panel [data-climate-choices] label { display: flex; align-items: center; }
        smartway-esp32-panel [data-climate-choices] input { width: auto; }
        smartway-esp32-panel label[data-check] { display: flex; align-items: center; gap: 8px; }
        smartway-esp32-panel label[data-check] input { width: auto; }
        smartway-esp32-panel [data-entity-toolbar] {
          display: flex; align-items: center; justify-content: space-between; flex-wrap: wrap; gap: 8px 16px;
        }
      </style>
      <ha-menu-button></ha-menu-button>
      <main>
        <h1>SmartWay ESP32 Panel</h1>
        <div data-workspace>
        <aside data-panel-sidebar>
          <nav aria-label="Panel selection">
            <h2>Panels</h2>
            <div data-panel-list></div>
            <p data-discovery-status role="status"></p>
          </nav>
        </aside>
        <div data-selected-panel hidden>
        <div data-panel-toolbar>
        <div role="tablist" aria-label="Panel settings" data-panel-tabs>
          <button type="button" role="tab" id="smartway-config-tab" aria-controls="smartway-config" aria-selected="true">Configuration</button>
          <button type="button" role="tab" id="smartway-display-tab" aria-controls="smartway-display" aria-selected="false" tabindex="-1">Display</button>
          <button type="button" role="tab" id="smartway-firmware-tab" aria-controls="smartway-firmware" aria-selected="false" tabindex="-1">Firmware<span data-firmware-update aria-hidden="true" hidden>↑</span></button>
        </div>
        <button type="button" data-apply disabled>Apply to Panel</button>
        </div>
        <p data-config-status role="status"></p>
        <div id="smartway-config" role="tabpanel" aria-labelledby="smartway-config-tab">
        <section aria-label="Assigned areas">
          <h2>Assigned areas</h2>
          <div data-area-bar>
            <div data-pages></div>
            <div data-area-add>
              <select data-area aria-label="Area to add"></select>
              <button type="button" data-area-icon="add" data-add-area aria-label="Add selected area" title="Add selected area">+</button>
            </div>
          </div>
          <div data-area-photo hidden>
            <div data-actions>
              <label>Room photo<input type="file" accept="image/*" data-photo-file></label>
              <button type="button" data-remove-photo>Remove photo</button>
              <span data-photo-status role="status"></span>
            </div>
          </div>
        </section>
        <section data-entities hidden>
          <div data-room-heading>
            <h2 data-title></h2>
            <div data-room-actions>
              <button type="button" data-area-icon="favorite"></button>
              <button type="button" data-area-icon="remove">×</button>
            </div>
          </div>
          <div data-entity-toolbar>
            <div role="tablist" data-entity-tabs aria-label="Entity type"></div>
            <label data-check><input type="checkbox" data-all-areas>Show entities from other areas</label>
          </div>
          <div role="tabpanel" id="smartway-area-widgets">
            <div data-grid data-widget-grid><button type="button" data-area-icon="add" data-add-widget>+</button></div>
            <section data-scenes hidden>
              <h3>Scene buttons</h3>
              <div data-grid data-scene-list></div>
              <div data-actions>
                <button type="button" data-area-icon="add" data-add-scene
                  aria-label="Add scene" title="Add scene" aria-expanded="false"
                  aria-controls="smartway-scene-picker">+</button>
                <label id="smartway-scene-picker" hidden>
                  Home Assistant scene<select data-scene-picker></select>
                </label>
              </div>
            </section>
          </div>
        </section>
        </div>
        <section id="smartway-display" role="tabpanel" aria-labelledby="smartway-display-tab" hidden>
          <h2>Display</h2>
          <section data-display-card>
          <h3>Screen and wake</h3>
          <div data-display-fields>
            <label>Turn screen off after (seconds)
              <input type="number" data-screen-off min="0" max="86400" step="1" required disabled>
            </label>
            <label data-check><input type="checkbox" data-click-sound disabled>Click sound</label>
            <label>Theme
              <select data-theme disabled>
                <option value="slate">Slate</option>
                <option value="graphite">Graphite</option>
                <option value="warm">Warm</option>
                <option value="teal">Teal</option>
              </select>
            </label>
            <label data-motion-row>Remote motion sensor
              <select data-motion-sensor disabled><option value="">None</option></select>
            </label>
          </div>
          <p>Use 0 to keep the screen on, or enter at least 15 seconds.</p>
          </section>
          <section data-display-card>
          <h3>Screensaver</h3>
          <div data-display-fields>
            <label>Clock
              <select data-saver-mode disabled>
                <option value="off">Off</option>
                <option value="digital">Digital clock</option>
                <option value="analog">Analog clock</option>
              </select>
            </label>
            <label data-saver-option hidden>Start after (seconds)
              <input type="number" data-saver-delay min="5" max="86400" step="1" value="15" required>
            </label>
            <label data-saver-option hidden>Weather
              <select data-saver-weather><option value="">None</option></select>
            </label>
            <label data-digital-option hidden>Time format
              <select data-saver-format>
                <option value="24h">24-hour</option>
                <option value="12h">12-hour (AM/PM)</option>
              </select>
            </label>
          </div>
          </section>
          <section data-display-card>
            <h3>Home page</h3>
            <div data-display-fields>
              <label>Areas per row
                <select data-home-columns disabled>
                  <option value="0">Off</option>
                  <option value="2">2 areas per row</option>
                  <option value="3">3 areas per row</option>
                </select>
              </label>
              <label>Home page title<input data-home-title maxlength="36" placeholder="Home" disabled></label>
            </div>
            <div data-actions>
              <label>Home page header photo<input type="file" data-home-photo accept="image/*" disabled></label>
              <button type="button" data-remove-home-photo disabled>Remove photo</button>
            </div>
            <p data-home-photo-status role="status"></p>
          </section>
          <section data-display-card data-scenes-page-settings hidden>
            <h3>Scenes page</h3>
            <label data-check><input type="checkbox" data-enable-scenes-page>Enable Scenes page</label>
          </section>
          <section data-display-card>
            <h3>Network</h3>
            <dl>
              <dt>Ethernet IP</dt><dd data-panel-ethernet>—</dd>
              <dt>Wi-Fi IP</dt><dd data-panel-wifi>—</dd>
              <dt>Active MQTT connection</dt><dd data-panel-network>—</dd>
              <dt>Home Assistant layout</dt><dd data-panel-layout-status>—</dd>
            </dl>
          </section>
          <section data-display-card>
            <div data-display-heading>
              <h3>Panel and backup</h3>
              <button type="button" data-remove-panel title="Remove Panel" aria-label="Remove Panel">×</button>
            </div>
            <p>Panel ID: <strong data-display-panel-id></strong></p>
            <div data-actions>
              <button type="button" data-export-panel disabled>Download backup</button>
              <button type="button" data-import-panel disabled>Restore backup</button>
              <input type="file" data-panel-backup-file accept=".json,application/json" hidden>
            </div>
            <p data-panel-backup-status role="status"></p>
            <div data-actions>
              <label>Copy configuration from
                <select data-copy-source disabled><option value="">Select another panel</option></select>
              </label>
              <button type="button" data-copy-panel disabled>Copy configuration</button>
            </div>
            <p data-remove-status role="status"></p>
          </section>
          <p data-display-status role="status"></p>
        </section>
        <section id="smartway-firmware" role="tabpanel" aria-labelledby="smartway-firmware-tab" hidden>
          <h2>Panel firmware</h2>
          <dl>
            <dt>Connection</dt><dd data-ota-connection>Checking…</dd>
            <dt>Installed version</dt><dd data-ota-installed>Checking…</dd>
            <dt>Available release</dt><dd data-ota-available>Checking…</dd>
          </dl>
          <div data-actions>
            <button type="button" data-ota-check>Check for updates</button>
            <button type="button" data-ota-start disabled>Update Panel</button>
          </div>
          <p data-ota-source role="status"></p>
          <progress data-ota-progress max="100" aria-label="Firmware update progress" hidden></progress>
          <p data-ota-status role="status"></p>
          <p data-ota-error role="alert"></p>
        </section>
        </div>
        </div>
      </main>`;
    this.root = this.querySelector("main");
    this.areaPicker = this.querySelector("[data-area]");
    const scenesPageSettings = this.querySelector("[data-scenes-page-settings]");
    const sceneEditor = this.querySelector("[data-scenes]").cloneNode(true);
    sceneEditor.removeAttribute("data-scenes");
    sceneEditor.querySelector("h3").remove();
    sceneEditor.querySelector("#smartway-scene-picker").id = "smartway-page-scene-picker";
    sceneEditor.querySelector("[data-add-scene]").setAttribute("aria-controls", "smartway-page-scene-picker");
    scenesPageSettings.append(sceneEditor);
    this.scenesPageEditor = sceneEditor;
    this.scenesPageToggle = scenesPageSettings.querySelector("input");
    this.scenesPageToggle.onchange = () => {
      this.scenesPage.enabled = this.scenesPageToggle.checked;
      this.renderScenesPage();
      this.updateButtons();
    };
    this.status = this.querySelector("[data-config-status]");
    this.pages = [];
    this.pendingAreaPhotos = new Map();
    this.type = "light";
    this.activePanelTab = "smartway-config-tab";
    this.cardStates = [];
    this.querySelector("ha-menu-button").hass = this.homeAssistant;
    this.areaPicker.addEventListener("change", () => this.updateButtons());
    this.querySelector("[data-add-area]").onclick = () => {
      const area = this.areaPicker.value;
      if (!area) return;
      this.pages.push({area, widgets: []});
      this.activeArea = area;
      this.render();
    };
    this.querySelector("[data-photo-file]").onchange = event => {
      const file = event.target.files[0];
      event.target.value = "";
      if (file) this.stageAreaPhoto(file);
    };
    this.querySelector("[data-remove-photo]").onclick = () => this.stageAreaPhoto();
    this.querySelector("[data-home-photo]").onchange = event => {
      const file = event.target.files[0];
      event.target.value = "";
      if (file) this.stageHomePhoto(file);
    };
    this.querySelector("[data-remove-home-photo]").onclick = () => this.stageHomePhoto();
    this.addWidgetButton = this.querySelector("[data-add-widget]");
    this.addWidgetButton.onclick = () => {
      const entity = this.candidates.find(({id}) => !this.page.widgets.some(widget => widget.entity === id));
      if (!entity || this.page.widgets.length >= this.data.max_widgets) return;
      this.page.widgets.push({entity: entity.id, label: ""});
      this.renderWidgets();
      [...this.querySelectorAll("[data-widget-entity]")]
        .find(card => card.dataset.widgetEntity === entity.id)?.querySelector("[data-entity-trigger]")?.focus();
    };
    this.querySelector("[data-apply]").onclick = () => {
      if (this.activePanelTab === "smartway-display-tab") this.saveDisplay();
      else if (this.activePanelTab === "smartway-config-tab") {
        this.load({pages: this.pages});
      }
    };
    this.querySelector("[data-ota-check]").onclick = () => this.refreshFirmware(true);
    this.querySelector("[data-ota-start]").onclick = () => this.startUpdate();
    this.querySelector("[data-remove-panel]").onclick = () => this.removePanel();
    this.querySelector("[data-export-panel]").onclick = () => this.backupPanel();
    const copySource = this.querySelector("[data-copy-source]");
    copySource.onchange = () => this.updateButtons();
    this.querySelector("[data-copy-panel]").onclick = () => this.backupPanel(null, copySource.value);
    const backupFile = this.querySelector("[data-panel-backup-file]");
    this.querySelector("[data-import-panel]").onclick = () => backupFile.click();
    backupFile.onchange = () => {
      const [file] = backupFile.files;
      backupFile.value = "";
      if (file) this.backupPanel(file);
    };
    const panelTabs = [...this.querySelectorAll("[data-panel-tabs] [role=tab]")];
    for (const [index, tab] of panelTabs.entries()) {
      tab.onclick = () => this.showPanelTab(tab, panelTabs);
      tab.onkeydown = event => {
        if (!["ArrowLeft", "ArrowRight", "Home", "End"].includes(event.key)) return;
        event.preventDefault();
        const next = panelTabs[{
          Home: 0, End: panelTabs.length - 1,
          ArrowLeft: (index + panelTabs.length - 1) % panelTabs.length,
          ArrowRight: (index + 1) % panelTabs.length,
        }[event.key]];
        next.click();
        next.focus();
      };
    }
    this.allAreasPicker = this.querySelector("[data-all-areas]");
    this.allAreasPicker.onchange = () => this.renderWidgets();
    this.querySelector("[data-saver-mode]").onchange = () => this.updateScreensaverFields();
    const display = this.querySelector("#smartway-display");
    display.addEventListener("input", () => this.updateButtons());
    display.addEventListener("change", () => this.updateButtons());
    this.refreshPanels();
  }

  connectedCallback() {
    this.panelTimer = setInterval(() => {
      this.refreshPanels();
      if (this.activePanelTab !== "smartway-firmware-tab") this.refreshFirmware();
    }, 4000);
  }

  async refreshPanels() {
    if (!this.root || this.loadingPanels) return;
    this.loadingPanels = true;
    const status = this.querySelector("[data-discovery-status]");
    try {
      const panels = await this.homeAssistant.callWS({type: "smartway_esp32_panel/panels"});
      const list = this.querySelector("[data-panel-list]");
      if (JSON.stringify(panels) !== JSON.stringify(this.panels)) {
        this.panels = panels;
        list.replaceChildren(...panels.map(panel => {
          const button = document.createElement("button");
          button.type = "button";
          button.textContent = `${panel.name} · ${panel.online ? "Online" : "Offline"}`;
          button.dataset.panelId = panel.id;
          button.setAttribute("aria-current", String(panel.id === this.panelId));
          button.onclick = () => this.selectPanel(panel.id);
          return button;
        }));
      }
      status.textContent = panels.length ? "" : "Waiting for a SmartWay panel to connect to MQTT.";
      if (!panels.some(panel => panel.id === this.panelId) && !this.panelActionPending()) {
        if (this.panelId || panels.length) this.resetPanel(panels[0]?.id);
      }
      const selected = panels.find(panel => panel.id === this.panelId);
      this.renderPanelNetwork(selected);
      if (this.data && selected?.installed >= 45 && !this.data.home_supported && !this.savingDisplay) {
        this.data.home_supported = true;
        for (const selector of ["[data-home-columns]", "[data-home-title]"]) {
          const field = this.querySelector(selector);
          field.disabled = false;
          field.title = "";
        }
        this.updateHomePhotoControls();
      }
    } catch (error) {
      status.textContent = error.message ?? "Unable to check for panels.";
    } finally {
      this.loadingPanels = false;
    }
  }

  selectPanel(id) {
    if (this.panelActionPending()) return;
    if (id === this.panelId) {
      if (!this.data) this.load();
      return;
    }
    const hasDraft = this.pendingAreaPhotos.size || this.pendingHomePhoto !== undefined ||
      (this.savedPages !== undefined && JSON.stringify(this.pages) !== this.savedPages) ||
      (this.savedDisplay !== undefined && this.displaySettingsSnapshot() !== this.savedDisplay);
    if (hasDraft && !window.confirm("Discard unapplied changes and switch panels?")) return;
    this.querySelector("[data-remove-status]").textContent = "";
    this.resetPanel(id);
  }

  panelActionPending() {
    return this.busy || this.savingDisplay || this.startingFirmware || this.removingPanel || this.backingUpPanel ||
      this.preparingAreaPhoto || this.preparingHomePhoto;
  }

  async backupPanel(file, sourceId) {
    if (!this.panelId || this.panelActionPending()) return;
    const id = this.panelId;
    const name = this.panels.find(panel => panel.id === id)?.name ?? id;
    const status = this.querySelector("[data-panel-backup-status]");
    this.backingUpPanel = true;
    status.textContent = "";
    this.updateButtons();
    try {
      if (!file && !sourceId) {
        const backup = await this.panelWS("panel_backup");
        const url = URL.createObjectURL(new Blob([JSON.stringify(backup)], {type: "application/json"}));
        const link = document.createElement("a");
        link.href = url;
        link.download = `smartway-${id}-backup.json`;
        link.click();
        setTimeout(() => URL.revokeObjectURL(url), 1000);
        status.textContent = "Backup downloaded.";
        return;
      }
      if (sourceId) {
        const source = this.panels.find(panel => panel.id === sourceId);
        if (!source || sourceId === id) return;
        if (!window.confirm(`Copy the saved configuration from ${source.name} (${source.id}) to ${name} (${id})? This replaces the destination’s settings, photos, and unapplied edits.`)) return;
        await this.panelWS("panel_backup", {copy_from: sourceId});
      } else {
        if (file.size > 2500000) throw new Error("The backup file is too large.");
        let backup;
        try {
          backup = JSON.parse(await file.text());
        } catch {
          throw new Error("Choose a SmartWay panel backup JSON file.");
        }
        if (backup?.format !== "smartway-panel" || backup.version !== 1 ||
            typeof backup.source_panel !== "string") {
          throw new Error("This file is not a supported SmartWay panel backup.");
        }
        if (!window.confirm(`Restore the backup from ${backup.source_panel} to ${name}? This replaces the selected panel’s saved settings, photos, and any unapplied edits.`)) return;
        await this.panelWS("panel_backup", {restore: backup});
      }
      this.pendingAreaPhotos.clear();
      this.pendingHomePhoto = undefined;
      this.layoutConfirmation = null;
      await this.load();
      status.textContent = sourceId ? `Configuration copied to ${name}.` : `Backup restored to ${name}.`;
    } catch (error) {
      status.textContent = error.message ?? "Unable to complete the panel backup operation.";
    } finally {
      this.backingUpPanel = false;
      this.updateButtons();
    }
  }

  async removePanel() {
    if (!this.panelId || this.panelActionPending()) return;
    const panel = this.panels.find(item => item.id === this.panelId);
    if (!panel || !window.confirm(
      `Remove ${panel.name}? Its saved configuration and photos will be permanently deleted. It can be discovered again when it reconnects to MQTT.`
    )) return;
    const status = this.querySelector("[data-remove-status]");
    this.removingPanel = true;
    this.updateButtons();
    status.textContent = "";
    try {
      await this.panelWS("remove_panel", {confirm: true});
      this.resetPanel();
      status.textContent = `${panel.name} removed.`;
    } catch (error) {
      status.textContent = error.message ?? "Unable to remove the panel.";
    } finally {
      this.removingPanel = false;
      this.updateButtons();
      this.refreshPanels();
    }
  }

  resetPanel(id) {
    this.panelId = id;
    this.querySelector("[data-display-panel-id]").textContent = id ?? "—";
    this.renderPanelNetwork(this.panels?.find(panel => panel.id === id));
    this.querySelector("[data-panel-backup-status]").textContent = "";
    this.firmwareRequest = undefined;
    this.showFirmwareUpdate();
    this.data = undefined;
    this.pages = [];
    this.activeArea = undefined;
    this.savedPages = undefined;
    this.scenesPage = undefined;
    this.savedDisplay = undefined;
    this.pendingAreaPhotos.clear();
    this.pendingHomePhoto = undefined;
    this.layoutConfirmation = null;
    this.allAreasPicker.checked = false;
    for (const field of this.querySelectorAll("[data-display-status], [data-ota-error], [data-ota-status], [data-ota-installed], [data-ota-connection], [data-ota-available]"))
      field.textContent = "";
    this.querySelector("[data-ota-progress]").hidden = true;
    this.querySelector("[data-ota-start]").disabled = true;
    for (const button of this.querySelectorAll("[data-panel-id]"))
      button.setAttribute("aria-current", String(button.dataset.panelId === id));
    this.querySelector("[data-selected-panel]").hidden = !id;
    if (id) {
      this.load();
      this.refreshFirmware();
    }
  }

  renderPanelNetwork(panel) {
    const network = panel?.network ?? {};
    this.querySelector("[data-panel-ethernet]").textContent = network.ethernet_ip ?? "—";
    this.querySelector("[data-panel-wifi]").textContent = network.wifi_ip ?? "—";
    const active = {ethernet: "Ethernet", wifi: "Wi-Fi"}[network.active];
    this.querySelector("[data-panel-network]").textContent = !panel?.online ? "Offline" :
      network.mqtt_ip ? [active, network.mqtt_ip].filter(Boolean).join(" · ") : "Interface not reported";
    this.querySelector("[data-panel-layout-status]").textContent = panel?.ha_receiving === true ? "Receiving" :
      panel?.ha_receiving === false ? "Waiting for layout" : "—";
  }

  panelWS(command, data = {}) {
    return this.homeAssistant.callWS({type: `smartway_esp32_panel/${command}`, panel_id: this.panelId, ...data});
  }

  showPanelTab(activeTab, tabs) {
    this.activePanelTab = activeTab.id;
    tabs.forEach(tab => {
      const selected = tab === activeTab;
      tab.setAttribute("aria-selected", selected);
      tab.tabIndex = selected ? 0 : -1;
      this.querySelector(`#${tab.getAttribute("aria-controls")}`).hidden = !selected;
    });
    clearInterval(this.firmwareTimer);
    if (activeTab.id === "smartway-firmware-tab") {
      this.refreshFirmware();
      this.firmwareTimer = setInterval(() => this.refreshFirmware(), 500);
    }
    this.updateButtons();
  }

  disconnectedCallback() {
    clearInterval(this.firmwareTimer);
    clearInterval(this.panelTimer);
  }

  showFirmwareUpdate(version) {
    const tab = this.querySelector("#smartway-firmware-tab");
    const message = version ? `Update available · ${version}` : "";
    tab.querySelector("[data-firmware-update]").hidden = !message;
    tab.title = message;
    tab.setAttribute("aria-label", message ? `Firmware · ${message}` : "Firmware");
  }

  async refreshFirmware(check = false) {
    if (!this.panelId || (this.firmwareRequest && !check)) return;
    const request = this.firmwareRequest = Symbol();
    const field = name => this.querySelector(`[data-ota-${name}]`);
    const version = sequence => sequence >= 52 ? `v1.0.${sequence - 1}` : `Release ${sequence}`;
    try {
      if (check) field("check").disabled = true;
      const info = await this.panelWS("update_status", check ? {check: true} : {});
      if (this.firmwareRequest !== request) return;
      const steps = {checking: "Checking GitHub…", downloading: "Downloading firmware…",
        verifying: "Verifying firmware…"};
      const checked = info.checked ? "Last successful GitHub check " + new Date(info.checked).toLocaleString() : "";
      const source = steps[info.check_phase] || [info.check_error, checked].filter(Boolean).join(" ");
      if (field("source").textContent !== source) field("source").textContent = source;
      field("check").disabled = check || !!info.check_phase;
      this.showFirmwareUpdate(info.installed !== null && info.available > info.installed
        ? version(info.available) : undefined);
      field("connection").textContent = info.online ? "Online" : "Offline";
      field("installed").textContent = info.installed === null ? "Awaiting version report"
        : `${version(info.installed)}${info.online ? "" : " (last reported)"}`;
      field("available").textContent = info.available === null ? (info.check_phase ? "Checking…" : "No verified firmware available") : version(info.available);
      const statuses = {
        idle: info.online ? "" : "Bring the panel online to start an update.",
        requested: info.installed === null
          ? "Update requested. Waiting for the new release to boot and report its version."
          : "Waiting for the panel to acknowledge the update…",
        downloading: `Writing ${version(info.target)} · ${info.percent ?? 0}%`,
        rebooting: "Image verified. Waiting for the panel to reboot…",
        verifying: "Panel restarted. Verifying the new firmware…",
        success: `${version(info.target)} installed and verified.`,
        rolled_back: `The panel restarted on ${version(info.installed)}. ${version(info.target)} did not stay installed.`,
        failed: info.percent === null
          ? `${version(info.target)} failed before the panel reported progress.`
          : info.percent < 100
            ? `${version(info.target)} failed at ${info.percent}%.`
            : `${version(info.target)} reached 100%, but the panel did not confirm installation.`,
        unconfirmed: "The panel did not confirm the update. Check its connection and installed version.",
      };
      const status = field("status");
      const description = statuses[info.phase] ?? "";
      const reset = {4: "firmware crash", 5: "interrupt watchdog", 6: "task watchdog",
        7: "watchdog", 9: "low supply voltage", 15: "CPU lockup"}[info.reset_reason];
      const detail = info.phase === "failed" && info.error ? ` Panel error: ${info.error}.`
        : info.phase === "rolled_back" && reset ? ` Panel reported: ${reset}.` : "";
      if (status.textContent !== description + detail) status.textContent = description + detail;
      const progress = field("progress");
      progress.hidden = !["downloading", "rebooting", "verifying"].includes(info.phase);
      if (["rebooting", "verifying"].includes(info.phase)) progress.value = 100;
      else if (info.percent === null) progress.removeAttribute("value");
      else progress.value = info.percent;
      field("start").disabled = check || this.startingFirmware || this.removingPanel || !info.can_update;
    } catch (error) {
      if (this.firmwareRequest !== request) return;
      field("start").disabled = true;
      field("check").disabled = false;
      field("connection").textContent = "Unknown";
      field("status").textContent = error.message ?? "Could not check firmware status.";
    } finally {
      if (this.firmwareRequest === request) this.firmwareRequest = undefined;
    }
  }

  async startUpdate() {
    if (this.panelActionPending()) return;
    const button = this.querySelector("[data-ota-start]");
    const errorField = this.querySelector("[data-ota-error]");
    this.startingFirmware = true;
    button.disabled = true;
    errorField.textContent = "";
    try {
      await this.panelWS("update");
    } catch (error) {
      errorField.textContent = error.message ?? "Could not request the update.";
    } finally {
      this.startingFirmware = false;
      this.refreshFirmware();
    }
  }

  async load(binding) {
    if (this.busy || this.removingPanel || (binding && (this.savingDisplay || this.preparingAreaPhoto))) return;
    const layoutChanged = binding && JSON.stringify(binding.pages) !== this.savedPages;
    let savedSomething = false;
    this.busy = true;
    if (binding) this.layoutConfirmation = null;
    this.status.textContent = binding ? "Saving…" : "";
    this.render();
    try {
      if (!binding || layoutChanged) {
        this.data = await this.panelWS("editor", binding ? {binding} : {});
        this.pages = this.data.pages;
        this.savedPages = JSON.stringify(this.pages);
        if (!binding) this.scenesPage = this.data.scenes_page;
        savedSomething = Boolean(binding);
      }
      if (binding) {
        for (const [area, pixels] of this.pendingAreaPhotos) {
          const result = await this.panelWS("editor", {area_photo: {area, pixels}});
          this.data.area_photos = result.area_photos;
          this.pendingAreaPhotos.delete(area);
          savedSomething = true;
        }
      }
      if (!binding) this.querySelector("[data-screen-off]").value = this.data.screen_off_seconds ?? 0;
      if (!binding) this.querySelector("[data-click-sound]").checked = this.data.click_sound ?? true;
      if (!binding) this.querySelector("[data-home-columns]").value = this.data.home_columns ?? 0;
      if (!binding) this.querySelector("[data-home-title]").value = this.data.home_title ?? "";
      if (!binding) this.querySelector("[data-theme]").value = this.data.theme ?? "slate";
      if (!binding) {
        const motion = this.querySelector("[data-motion-sensor]");
        const selected = this.data.motion_sensor ?? "";
        const sensors = (this.data.motion_sensors ?? []).slice().sort((a, b) => a.name.localeCompare(b.name));
        motion.replaceChildren(new Option("None", ""), ...sensors.map(({id, name}) => new Option(`${name} (${id})`, id)));
        if (selected && !sensors.some(({id}) => id === selected))
          motion.append(new Option(`Unavailable (${selected})`, selected));
        motion.value = selected;
        motion.disabled = this.data.motion_sensors === undefined;
        addEntitySearch(motion);
        const saver = this.data.screensaver ?? {mode: "off", delay: 15, weather: ""};
        this.querySelector("[data-saver-mode]").value = saver.mode;
        this.querySelector("[data-saver-delay]").value = saver.delay;
        this.querySelector("[data-saver-format]").value = saver.clock_format ?? "24h";
        const weather = this.querySelector("[data-saver-weather]");
        const entities = this.data.weather_entities ?? [];
        weather.replaceChildren(new Option("None", ""), ...entities.map(({id, name}) => new Option(name, id)));
        if (saver.weather && !entities.some(({id}) => id === saver.weather))
          weather.append(new Option(`Unavailable (${saver.weather})`, saver.weather));
        weather.value = saver.weather;
        addEntitySearch(weather);
        this.updateScreensaverFields();
      }
      this.querySelector("[data-screen-off]").disabled = false;
      this.querySelector("[data-click-sound]").disabled = false;
      this.querySelector("[data-theme]").disabled = false;
      this.querySelector("[data-home-columns]").disabled = !this.data.home_supported;
      this.querySelector("[data-home-title]").disabled = !this.data.home_supported || this.data.home_title === undefined;
      this.updateHomePhotoControls();
      this.querySelector("[data-home-columns]").title = this.data.home_supported ? "" : "Requires panel firmware 45 or later";
      this.querySelector("[data-saver-mode]").disabled = false;
      if (!binding) this.savedDisplay = this.displaySettingsSnapshot();
      if (!this.page) this.activeArea = this.pages[0]?.area;
      this.status.textContent = layoutChanged ? "Saved in Home Assistant. Waiting for the panel…"
        : binding ? "Area photo changes saved." : "";
      if (layoutChanged) this.confirmLayout(this.data.layout_revision);
    } catch (error) {
      const message = error.message ?? (binding ? "Unable to save changes." : "Unable to load panel settings.");
      this.status.textContent = savedSomething ? `Some changes were saved. Apply again to retry. ${message}` : message;
    } finally {
      this.busy = false;
      this.render();
    }
  }

  async confirmLayout(revision) {
    if (!revision) {
      this.status.textContent = "Saved in Home Assistant.";
      return;
    }
    const request = Symbol();
    this.layoutConfirmation = request;
    for (let attempt = 0; attempt < 10; attempt++) {
      if (!this.isConnected || this.layoutConfirmation !== request) return;
      try {
        const status = await this.panelWS("update_status");
        if (this.layoutConfirmation !== request) return;
        if (status.layout_revision === revision) {
          this.status.textContent = "Applied to panel.";
          return;
        }
        if (status.online && status.installed !== null && status.installed < 39) {
          this.status.textContent = "Saved in Home Assistant. Update to release 39 or later for panel confirmation.";
          return;
        }
      } catch {
        // Keep waiting through a brief Home Assistant connection interruption.
      }
      await new Promise(resolve => setTimeout(resolve, 1000));
    }
    if (this.layoutConfirmation === request)
      this.status.textContent = "Saved in Home Assistant. The panel has not confirmed the update yet.";
  }

  updateScreensaverFields() {
    const mode = this.querySelector("[data-saver-mode]").value;
    for (const field of this.querySelectorAll("[data-saver-option]")) field.hidden = mode === "off";
    this.querySelector("[data-digital-option]").hidden = mode !== "digital";
  }

  displaySettingsSnapshot() {
    const selectors = [
      "[data-screen-off]", "[data-click-sound]", "[data-motion-sensor]", "[data-theme]", "[data-home-columns]",
      "[data-home-title]", "[data-saver-mode]", "[data-saver-delay]", "[data-saver-weather]",
      "[data-saver-format]",
    ];
    const fields = selectors.map(selector => {
      const field = this.querySelector(selector);
      return field.type === "checkbox" ? field.checked : field.value;
    });
    return JSON.stringify([...fields, this.scenesPage]);
  }

  async saveDisplay() {
    if (this.busy || this.savingDisplay || this.removingPanel || this.preparingHomePhoto || !this.data) return;
    const input = this.querySelector("[data-screen-off]");
    const sound = this.querySelector("[data-click-sound]");
    const motion = this.querySelector("[data-motion-sensor]");
    const theme = this.querySelector("[data-theme]");
    const home = this.querySelector("[data-home-columns]");
    const title = this.querySelector("[data-home-title]");
    const mode = this.querySelector("[data-saver-mode]");
    const delay = this.querySelector("[data-saver-delay]");
    const weather = this.querySelector("[data-saver-weather]");
    const format = this.querySelector("[data-saver-format]");
    const status = this.querySelector("[data-display-status]");
    input.setCustomValidity("");
    if (input.valueAsNumber > 0 && input.valueAsNumber < 15)
      input.setCustomValidity("Use 0 or at least 15 seconds.");
    if (!input.reportValidity()) {
      input.setCustomValidity("");
      return;
    }
    if (mode.value !== "off") {
      delay.setCustomValidity(input.valueAsNumber && delay.valueAsNumber >= input.valueAsNumber
        ? "Start the screensaver before the screen turns off." : "");
      if (!delay.reportValidity()) return;
    }
    const saveHome = !home.disabled;
    const saveTitle = !title.disabled;
    const saveMotion = !motion.disabled;
    const photo = this.pendingHomePhoto;
    const fields = [input, sound, theme, mode, delay, weather, format,
      ...(saveHome ? [home] : []), ...(saveTitle ? [title] : []), ...(saveMotion ? [motion] : [])];
    this.savingDisplay = true;
    this.renderScenesPage();
    this.updateButtons();
    this.updateHomePhotoControls();
    for (const field of fields) field.disabled = true;
    try {
      const result = await this.panelWS("editor", {
        screen_off_seconds: input.valueAsNumber, click_sound: sound.checked,
        ...(saveMotion ? {motion_sensor: motion.value} : {}),
        theme: theme.value, ...(saveHome ? {home_columns: Number(home.value)} : {}),
        ...(saveTitle ? {home_title: title.value} : {}),
        ...(this.scenesPage ? {scenes_page: this.scenesPage} : {}),
        ...(photo === undefined ? {} : {area_photo: {area: "__smartway_home__", pixels: photo}}),
        screensaver: {mode: mode.value, delay: delay.validity.valid ? delay.valueAsNumber : 15,
          weather: weather.value, clock_format: format.value},
      });
      input.value = result.screen_off_seconds;
      sound.checked = result.click_sound;
      if (saveMotion) motion.value = result.motion_sensor;
      theme.value = result.theme;
      if (saveHome) home.value = result.home_columns;
      if (saveTitle) title.value = result.home_title;
      delay.value = result.screensaver.delay;
      this.data.home_photo = result.home_photo;
      this.scenesPage = result.scenes_page;
      this.pendingHomePhoto = undefined;
      this.savedDisplay = this.displaySettingsSnapshot();
      status.textContent = "Panel settings saved.";
    } catch (error) {
      status.textContent = error.message ?? "Unable to save the display setting.";
    } finally {
      for (const field of fields) field.disabled = false;
      this.savingDisplay = false;
      this.renderScenesPage();
      this.updateHomePhotoControls();
      this.updateButtons();
    }
  }

  get page() {
    return this.pages.find(({area}) => area === this.activeArea);
  }

  get area() {
    return this.data?.areas.find(({id}) => id === this.activeArea);
  }

  get candidates() {
    const entities = this.allAreasPicker.checked ? this.allEntities : this.area?.entities ?? [];
    return entities.filter(({domain}) => widgetTabForDomain(domain) === this.type);
  }

  get allEntities() {
    return (this.data?.areas ?? []).flatMap(({id, name, entities}) =>
      entities.map(entity => ({...entity, areaId: id, areaName: name})),
    ).concat((this.data?.unassigned_entities ?? []).map(entity => ({
      ...entity, areaName: "No area",
    })));
  }

  entityDisplayName(entity) {
    if (!entity) return "Unavailable entity";
    if (entity.name && entity.name !== entity.entity_id) return entity.name;
    const friendlyName = this.homeAssistant.states[entity.entity_id]?.attributes?.friendly_name;
    if (friendlyName && friendlyName !== entity.entity_id) return friendlyName;
    const name = entity.entity_id.slice(entity.entity_id.indexOf(".") + 1).replaceAll("_", " ");
    return name.charAt(0).toUpperCase() + name.slice(1);
  }

  async stageAreaPhoto(file) {
    if (!this.page || this.busy || this.preparingAreaPhoto) return;
    const area = this.activeArea;
    this.preparingAreaPhoto = file ? area : null;
    this.updatePhotoControls();
    this.updateButtons();
    try {
      const pixels = file ? await this.prepareRoomPhoto(file) : "";
      if (this.pages.some(page => page.area === area)) {
        if (pixels || this.data.area_photos?.includes(area)) this.pendingAreaPhotos.set(area, pixels);
        else this.pendingAreaPhotos.delete(area);
      }
    } catch (error) {
      this.status.textContent = error.message ?? "Unable to prepare the room photo.";
    } finally {
      this.preparingAreaPhoto = null;
      this.updatePhotoControls();
      this.updateButtons();
    }
  }

  updateHomePhotoControls() {
    const disabled = !this.data?.home_supported || this.data.home_photo === undefined ||
      this.preparingHomePhoto || this.savingDisplay;
    this.querySelector("[data-home-photo]").disabled = disabled;
    const photoPresent = this.pendingHomePhoto === undefined ? this.data?.home_photo : Boolean(this.pendingHomePhoto);
    this.querySelector("[data-remove-home-photo]").disabled = disabled || !photoPresent;
    this.querySelector("[data-home-photo-status]").textContent = this.preparingHomePhoto ? "Preparing header photo…"
      : this.pendingHomePhoto !== undefined ? (this.pendingHomePhoto ? "Header photo ready to apply." : "Header photo removal ready to apply.")
      : photoPresent ? "Header photo is set." : "";
  }

  async stageHomePhoto(file) {
    if (this.savingDisplay || this.preparingHomePhoto) return;
    this.preparingHomePhoto = Boolean(file);
    this.updateHomePhotoControls();
    this.updateButtons();
    try {
      this.pendingHomePhoto = file ? await this.prepareRoomPhoto(file, true)
        : this.data.home_photo ? "" : undefined;
    } catch (error) {
      this.querySelector("[data-display-status]").textContent = error.message ?? "Unable to prepare the header photo.";
    } finally {
      this.preparingHomePhoto = false;
      this.updateHomePhotoControls();
      this.updateButtons();
    }
  }

  async prepareRoomPhoto(file, header = false) {
    if (file.size > 20 * 1024 * 1024) throw new Error("Choose a photo smaller than 20 MB.");
    const photo = await createImageBitmap(file);
    const canvas = document.createElement("canvas");
    canvas.width = 480;
    canvas.height = 132;
    const context = canvas.getContext("2d");
    const scale = Math.max(canvas.width / photo.width, canvas.height / photo.height);
    const width = photo.width * scale;
    const height = photo.height * scale;
    try {
      context.drawImage(photo, (canvas.width - width) / 2, (canvas.height - height) / 2, width, height);
    } finally {
      photo.close();
    }
    const shade = context.createLinearGradient(0, 0, canvas.width, 0);
    shade.addColorStop(0, header ? "rgba(5, 9, 16, 0.65)" : "rgba(5, 9, 16, 0.76)");
    shade.addColorStop(1, header ? "rgba(5, 9, 16, 0.18)" : "rgba(5, 9, 16, 0.57)");
    context.fillStyle = shade;
    context.fillRect(0, 0, canvas.width, canvas.height);
    const rgba = context.getImageData(0, 0, canvas.width, canvas.height).data;
    const pixels = new Uint8Array(rgba.length / 2);
    for (let index = 0; index < rgba.length; index += 4) {
      const color = ((rgba[index] >> 3) << 11) | ((rgba[index + 1] >> 2) << 5) | (rgba[index + 2] >> 3);
      pixels[index / 2] = color & 255;
      pixels[index / 2 + 1] = color >> 8;
    }
    let binary = "";
    for (let index = 0; index < pixels.length; index += 8192) {
      binary += String.fromCharCode(...pixels.subarray(index, index + 8192));
    }
    return btoa(binary);
  }

  updatePhotoControls() {
    const pending = this.pendingAreaPhotos.get(this.activeArea);
    const photoPresent = pending === undefined ? this.data?.area_photos?.includes(this.activeArea) : Boolean(pending);
    const disabled = !this.page || this.busy || Boolean(this.preparingAreaPhoto);
    this.querySelector("[data-area-photo]").hidden = !this.page;
    this.querySelector("[data-photo-file]").disabled = disabled;
    this.querySelector("[data-remove-photo]").disabled = disabled || !photoPresent;
    this.querySelector("[data-photo-status]").textContent = this.preparingAreaPhoto === this.activeArea ? "Preparing photo…"
      : pending !== undefined ? (pending ? "Room photo ready to apply." : "Room photo removal ready to apply.")
      : photoPresent ? "Room photo is set." : "";
  }

  render() {
    const available = (this.data?.areas ?? []).filter(({id}) => !this.pages.some(({area}) => area === id));
    this.areaPicker.replaceChildren(new Option("Choose an area", ""),
      ...available.map(({id, name}) => new Option(name, id)));
    this.areaPicker.disabled = this.busy || !available.length || this.pages.length >= this.data?.max_areas;
    const navigation = this.querySelector("[data-pages]");
    navigation.replaceChildren();
    for (const page of this.pages) {
      const button = document.createElement("button");
      const name = this.data?.areas.find(({id}) => id === page.area)?.name ?? "Unavailable area";
      button.textContent = name;
      button.setAttribute("aria-pressed", String(this.activeArea === page.area));
      button.disabled = this.busy;
      button.onclick = () => {
        if (this.activeArea !== page.area) this.allAreasPicker.checked = false;
        this.activeArea = page.area;
        this.render();
      };
      navigation.append(button);
    }
    const name = this.area?.name ?? "Unavailable area";
    const index = this.pages.indexOf(this.page);
    const star = this.querySelector('[data-area-icon="favorite"]');
    star.textContent = index === 0 ? "★" : "☆";
    star.title = index === 0 ? `${name} is the startup area` : `Use ${name} as the startup area`;
    star.setAttribute("aria-label", `Use ${name} as the startup area`);
    star.setAttribute("aria-pressed", String(index === 0));
    star.disabled = this.busy || index < 0;
    star.onclick = () => {
      if (index < 1) return;
      this.pages.unshift(this.pages.splice(index, 1)[0]);
      this.render();
    };
    const remove = this.querySelector('[data-area-icon="remove"]');
    remove.title = `Remove ${name}`;
    remove.setAttribute("aria-label", remove.title);
    remove.disabled = this.busy || index < 0;
    remove.onclick = () => {
      this.pendingAreaPhotos.delete(this.activeArea);
      this.pages = this.pages.filter(({area}) => area !== this.activeArea);
      this.activeArea = this.pages[0]?.area;
      this.render();
    };
    this.updatePhotoControls();
    this.querySelector("[data-entities]").hidden = !this.page;
    this.querySelector("[data-title]").textContent = name;
    this.renderTabs();
    this.renderWidgets();
  }

  renderTabs() {
    const bar = this.querySelector("[data-entity-tabs]");
    bar.replaceChildren();
    for (const [index, [type, {title}]] of Object.entries(WIDGET_TYPES).entries()) {
      const button = document.createElement("button");
      button.id = `smartway-type-${type}`;
      button.setAttribute("role", "tab");
      button.setAttribute("aria-controls", "smartway-area-widgets");
      button.setAttribute("aria-selected", String(this.type === type));
      button.tabIndex = this.type === type ? 0 : -1;
      button.textContent = title;
      button.onclick = () => {
        this.type = type;
        this.renderTabs();
        this.renderWidgets();
        this.querySelector(`#smartway-type-${type}`)?.focus();
      };
      button.onkeydown = (event) => {
        const tabs = [...bar.children];
        const next = {Home: 0, End: tabs.length - 1,
          ArrowLeft: (index + tabs.length - 1) % tabs.length,
          ArrowRight: (index + 1) % tabs.length}[event.key];
        if (next === undefined) return;
        event.preventDefault();
        tabs[next].click();
      };
      bar.append(button);
    }
    this.querySelector("#smartway-area-widgets").setAttribute("aria-labelledby", `smartway-type-${this.type}`);
  }

  renderScenes() {
    const section = this.querySelector("[data-scenes]");
    section.hidden = !this.page || this.type !== "light" || !this.data?.max_scenes;
    if (section.hidden) return;

    this.renderSceneList(section, this.page, this.data.scene_choices, this.data.max_scenes);
  }

  renderScenesPage() {
    this.scenesPageEditor.parentElement.hidden = !this.scenesPage;
    if (!this.scenesPage) return;
    this.scenesPageToggle.checked = this.scenesPage.enabled;
    const disabled = this.busy || this.savingDisplay;
    this.scenesPageToggle.disabled = disabled;
    this.scenesPageEditor.hidden = !this.scenesPage.enabled;
    if (!this.scenesPage.enabled) return;
    this.renderSceneList(this.scenesPageEditor, this.scenesPage,
      this.data.scene_choices.filter(scene => !scene.managed), this.data.max_page_scenes, disabled);
  }

  renderSceneList(section, page, choices, limit, disabled = this.busy) {
    const scenes = page.scenes ?? [];
    const refresh = () => this.renderSceneList(section, page, choices, limit, disabled);
    const selected = new Set(scenes.map(scene => scene.entity));
    const available = choices.filter(({id}) => !selected.has(id));
    const option = ({id, name, entity_id}) => new Option(`${name} (${entity_id})`, id);
    const picker = section.querySelector("[data-scene-picker]");
    picker.replaceChildren(new Option("Select a scene", ""), ...available.map(option));
    const trigger = addEntitySearch(picker);
    const pickerLabel = picker.closest("label");
    const add = section.querySelector("[data-add-scene]");
    pickerLabel.hidden = true;
    add.setAttribute("aria-expanded", "false");
    add.disabled = disabled || !available.length || scenes.length >= limit;
    add.onclick = () => {
      pickerLabel.hidden = !pickerLabel.hidden;
      add.setAttribute("aria-expanded", String(!pickerLabel.hidden));
      if (!pickerLabel.hidden) trigger.focus();
    };
    picker.onchange = () => {
      if (add.disabled || !picker.value) return;
      page.scenes = [...scenes, {entity: picker.value, label: "", icon: ""}];
      refresh();
      this.updateButtons();
      section.querySelector("[data-scene-list] fieldset:last-child [data-entity-trigger]")?.focus();
    };

    const list = section.querySelector("[data-scene-list]");
    list.replaceChildren();
    for (const [index, scene] of scenes.entries()) {
      const card = document.createElement("fieldset");
      card.disabled = disabled;
      card.tabIndex = -1;
      card.innerHTML = `<legend>Scene ${index + 1}</legend>
        <label>Home Assistant scene<select></select></label>
        <label>Button label<input maxlength="36" placeholder="Use scene name"></label>
        <label>MDI icon<input maxlength="80" placeholder="mdi:palette"></label>
        <div data-actions>
          <button type="button" data-move="-1" aria-label="Move scene up">↑</button>
          <button type="button" data-move="1" aria-label="Move scene down">↓</button>
          <button type="button" data-remove-scene>Remove</button>
        </div>`;
      const select = card.querySelector("select");
      const current = choices.find(({id}) => id === scene.entity);
      select.append(current ? option(current) : new Option("Unavailable scene", scene.entity),
                    ...available.map(option));
      select.value = scene.entity;
      select.onchange = () => {
        scene.entity = select.value;
        refresh();
        this.updateButtons();
        list.children[index]?.querySelector("[data-entity-trigger]")?.focus();
      };
      const [label, icon] = card.querySelectorAll("input[maxlength]");
      addEntitySearch(select);
      label.value = scene.label;
      icon.value = scene.icon;
      label.oninput = () => { scene.label = label.value; this.updateButtons(); };
      icon.oninput = () => {
        const value = icon.value.trim().toLowerCase();
        scene.icon = value && !value.includes(":") ? `mdi:${value}` : value;
        this.updateButtons();
      };
      for (const button of card.querySelectorAll("[data-move]")) {
        const target = index + Number(button.dataset.move);
        button.disabled = !scenes[target];
        button.onclick = () => {
          [scenes[index], scenes[target]] = [scenes[target], scenes[index]];
          refresh();
          this.updateButtons();
          list.children[target]?.focus();
        };
      }
      card.querySelector("[data-remove-scene]").onclick = () => {
        scenes.splice(index, 1);
        refresh();
        this.updateButtons();
        (list.children[index] ?? list.lastElementChild ?? picker).focus();
      };
      list.append(card);
    }
  }

  renderWidgets() {
    this.renderScenes();
    this.renderScenesPage();
    const grid = this.querySelector("[data-widget-grid]");
    grid.replaceChildren();
    this.cardStates = [];
    const assigned = new Set(this.page?.widgets.map(({entity}) => entity) ?? []);
    const type = WIDGET_TYPES[this.type];
    const byId = new Map(this.allEntities.map(entity => [entity.id, entity]));
    const candidates = this.candidates;
    const visible = (this.page?.widgets ?? []).map(widget => ({
      widget,
      entity: byId.get(widget.entity),
    })).filter(({entity}) => widgetTabForDomain(entity?.domain ?? "light") === this.type);
    for (const [index, {widget, entity}] of visible.entries()) {
      const card = document.createElement("fieldset");
      card.innerHTML = `<legend></legend>
        <button type="button" data-area-icon="remove" data-remove-widget>×</button>
        <label>Entity<select></select></label>
        <label>Widget label<input maxlength="36" placeholder="Use entity name"></label>
        <span></span><div data-actions>
          <button type="button" data-move="-1" aria-label="Move widget up" title="Move widget up">↑</button>
          <button type="button" data-move="1" aria-label="Move widget down" title="Move widget down">↓</button>
        </div>`;
      card.tabIndex = -1;
      card.dataset.widgetIndex = index;
      card.dataset.widgetEntity = widget.entity;
      card.disabled = this.busy;
      card.querySelector("legend").textContent = this.entityDisplayName(entity);
      const select = card.querySelector("select");
      if (!entity) select.append(new Option("Unavailable entity", widget.entity));
      const options = candidates.filter(({id}) => id === widget.entity || !assigned.has(id));
      if (entity && !options.some(({id}) => id === entity.id)) options.unshift(entity);
      select.append(...options.map(candidate => {
        const name = this.entityDisplayName(candidate);
        const area = candidate.areaName && candidate.areaId !== this.activeArea ? ` (${candidate.areaName})` : "";
        const option = new Option(name + area, candidate.id);
        option.dataset.entityId = candidate.entity_id ?? candidate.id;
        return option;
      }));
      select.value = widget.entity;
      select.onchange = () => {
        widget.entity = select.value;
        for (const [key] of AC_MODE_FIELDS) delete widget[key];
        delete widget.ac_buttons;
        this.renderWidgets();
      };
      const label = card.querySelector("input[maxlength]");
      addEntitySearch(select);
      label.value = widget.label;
      label.oninput = () => { widget.label = label.value; this.updateButtons(); };
      const remove = card.querySelector("[data-remove-widget]");
      remove.title = `Remove ${entity ? this.entityDisplayName(entity) : "widget"}`;
      remove.setAttribute("aria-label", remove.title);
      for (const button of card.querySelectorAll("[data-move]")) {
        const destination = index + Number(button.dataset.move);
        button.disabled = !visible[destination];
        button.onclick = () => {
          const list = this.page.widgets;
          const from = list.indexOf(widget);
          const to = list.indexOf(visible[destination].widget);
          [list[from], list[to]] = [list[to], list[from]];
          this.renderWidgets();
          grid.querySelector(`[data-widget-index="${destination}"]`)?.focus();
        };
      }
      remove.onclick = () => {
        this.page.widgets = this.page.widgets.filter(item => item !== widget);
        this.renderWidgets();
        this.querySelector("[data-add-widget]").focus();
      };
      if (this.type === "remote") this.renderRemoteKeys(card, widget);
      if (this.type === "climate") {
        const actions = card.querySelector("[data-actions]");
        this.renderClimateChoices(card, widget, entity?.entity_id, actions);
        this.renderACButtons(card, widget, actions);
      }
      this.cardStates.push({element: card.querySelector("span"), entityId: entity?.entity_id});
      grid.append(card);
    }
    if (this.page && !grid.children.length) {
      const empty = document.createElement("p");
      empty.textContent = this.candidates.length ? "No widgets assigned in this tab." : "No matching entities in this area.";
      grid.append(empty);
    }
    this.addWidgetButton.title = `Add ${type.singular}`;
    this.addWidgetButton.setAttribute("aria-label", this.addWidgetButton.title);
    grid.append(this.addWidgetButton);
    this.updateButtons();
    this.updateStates();
  }

  renderClimateChoices(card, widget, entityId, before) {
    const attrs = this.homeAssistant.states[entityId]?.attributes ?? {};
    for (const [key, title] of AC_MODE_FIELDS) {
      const reported = Array.isArray(attrs[key]) ? attrs[key].filter(value => typeof value === "string") : [];
      const available = [...new Set([...reported, ...(widget[key] ?? [])])].slice(0, 32);
      if (!available.length) continue;
      const group = document.createElement("fieldset");
      const heading = document.createElement("legend");
      const choices = document.createElement("div");
      heading.textContent = title;
      choices.dataset.climateChoices = "";
      group.append(heading, choices);
      const checkboxes = available.map(value => {
        const label = document.createElement("label");
        const control = document.createElement("input");
        control.type = "checkbox";
        control.value = value;
        control.checked = widget[key] === undefined || widget[key].includes(value);
        label.append(control, value.replaceAll("_", " "));
        choices.append(label);
        return control;
      });
      const reset = document.createElement("button");
      reset.type = "button";
      reset.textContent = "Show all";
      reset.disabled = widget[key] === undefined;
      reset.onclick = () => {
        delete widget[key];
        for (const control of checkboxes) control.checked = true;
        reset.disabled = true;
        this.updateButtons();
      };
      for (const control of checkboxes) {
        control.onchange = () => {
          widget[key] = checkboxes.filter(item => item.checked).map(item => item.value);
          reset.disabled = false;
          this.updateButtons();
        };
      }
      group.append(reset);
      card.insertBefore(group, before);
    }
  }

  renderACButtons(card, widget, before) {
    const group = document.createElement("fieldset");
    const heading = document.createElement("legend");
    heading.textContent = "Extra controls";
    group.append(heading);
    const buttons = widget.ac_buttons ?? [];
    const targets = Object.values(this.homeAssistant.states)
      .filter(state => AC_BUTTON_DOMAINS.has(state.entity_id.split(".")[0]))
      .sort((a, b) => (a.attributes.friendly_name ?? a.entity_id)
        .localeCompare(b.attributes.friendly_name ?? b.entity_id));
    for (const button of buttons) {
      const row = document.createElement("div");
      row.innerHTML = `<label>Button label<input maxlength="20" required></label>
        <label>Home Assistant entity<select></select></label>
        <button type="button">Remove control</button>`;
      const label = row.querySelector("input");
      label.value = button.label;
      label.oninput = () => { button.label = label.value; this.updateButtons(); };
      const select = row.querySelector("select");
      for (const target of targets) {
        select.append(new Option(target.attributes.friendly_name ?? target.entity_id, target.entity_id));
      }
      if (!targets.some(target => target.entity_id === button.target))
        select.append(new Option(button.target, button.target));
      select.value = button.target;
      addEntitySearch(select);
      select.onchange = () => { button.target = select.value; this.updateButtons(); };
      row.querySelector("button").onclick = () => {
        widget.ac_buttons = buttons.filter(item => item !== button);
        if (!widget.ac_buttons.length) delete widget.ac_buttons;
        this.renderWidgets();
      };
      group.append(row);
    }
    const add = document.createElement("button");
    add.type = "button";
    add.textContent = "Add control";
    add.disabled = buttons.length >= 6 || !targets.length;
    add.onclick = () => {
      const target = targets[0];
      widget.ac_buttons = [...buttons, {
        label: (target.attributes.friendly_name ?? target.entity_id).slice(0, 20),
        target: target.entity_id,
      }];
      this.renderWidgets();
    };
    group.append(add);
    card.insertBefore(group, before);
  }

  renderRemoteKeys(card, widget) {
    const fields = document.createElement("div");
    fields.innerHTML = `<label>Remote device (optional)<input maxlength="80"></label>`;
    const device = fields.querySelector("input");
    device.value = widget.remote_device ?? "";
    device.oninput = () => {
      const value = device.value.trim();
      if (value) widget.remote_device = value;
      else delete widget.remote_device;
      this.updateButtons();
    };
    for (let index = 0; index < 3; index++) {
      const key = widget.remote_keys?.[index] ?? {label: "", command: ""};
      const row = document.createElement("div");
      row.innerHTML = `<label>Button ${index + 1} label<input maxlength="5"></label>
        <label>HA remote command<input maxlength="120" placeholder="Leave blank to hide button"></label>`;
      const [caption, command] = row.querySelectorAll("input");
      caption.value = key.label;
      command.value = key.command;
      const updateKey = () => {
        const keys = widget.remote_keys ?? [];
        while (keys.length <= index) keys.push({label: "", command: ""});
        keys[index] = {label: caption.value.trim(), command: command.value.trim()};
        while (keys.length && !keys.at(-1).label && !keys.at(-1).command) keys.pop();
        if (keys.length) widget.remote_keys = keys;
        else delete widget.remote_keys;
        this.updateButtons();
      };
      caption.oninput = updateKey;
      command.oninput = updateKey;
      fields.append(row);
    }
    card.insertBefore(fields, card.querySelector("[data-actions]"));
  }

  updateButtons() {
    const panelActionDisabled = !this.panelId || Boolean(this.panelActionPending());
    for (const selector of ["[data-remove-panel]", "[data-export-panel]", "[data-import-panel]"])
      this.querySelector(selector).disabled = panelActionDisabled;
    const copySource = this.querySelector("[data-copy-source]");
    const sources = (this.panels ?? []).filter(panel => panel.id !== this.panelId);
    const sourceChoices = JSON.stringify(sources.map(({id, name}) => [id, name]));
    if (copySource.dataset.choices !== sourceChoices) {
      const prior = copySource.value;
      copySource.replaceChildren(new Option("Select another panel", ""), ...sources.map(
        ({id, name}) => new Option(`${name} (${id})`, id)));
      if (sources.some(panel => panel.id === prior)) copySource.value = prior;
      copySource.dataset.choices = sourceChoices;
    }
    copySource.disabled = panelActionDisabled || !sources.length;
    this.querySelector("[data-copy-panel]").disabled = copySource.disabled || !copySource.value;
    this.querySelector("[data-add-area]").disabled = this.areaPicker.disabled || !this.areaPicker.value;
    const widgets = this.page?.widgets ?? [];
    this.querySelector("[data-add-widget]").disabled = this.busy || !this.page ||
      widgets.length >= this.data?.max_widgets ||
      !this.candidates.some(({id}) => !widgets.some(({entity}) => entity === id));
    const apply = this.querySelector("[data-apply]");
    if (this.activePanelTab === "smartway-display-tab") {
      apply.disabled = this.busy || this.savingDisplay || this.preparingHomePhoto || this.savedDisplay === undefined ||
        (this.pendingHomePhoto === undefined && this.displaySettingsSnapshot() === this.savedDisplay);
    } else {
      apply.disabled = this.activePanelTab !== "smartway-config-tab" || this.busy ||
        this.savingDisplay || this.preparingAreaPhoto || this.savedPages === undefined ||
        (!this.pendingAreaPhotos.size && JSON.stringify(this.pages) === this.savedPages);
    }
    if (this.removingPanel || this.backingUpPanel) apply.disabled = true;
  }

  updateStates() {
    for (const {element, entityId} of this.cardStates ?? []) {
      const state = this.homeAssistant.states[entityId]?.state ?? "unavailable";
      element.textContent = `Home Assistant state · ${state}`;
    }
  }
}

customElements.define("smartway-esp32-panel", SmartWayPanelEditor);
