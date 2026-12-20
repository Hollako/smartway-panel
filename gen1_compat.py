"""Adapt Portworld Gen 1 d0348b5 settings page for its actual Wi-Fi API."""
from pathlib import Path


def apply(dst):
    page = dst / "main/hub_ui/pages/hub_pages_life.c"
    code = page.read_text(encoding="utf8")
    if "wifi_management_stop_user();" not in code:
        raise RuntimeError("Unexpected settings page")
    code = code.replace('#include "app_features.h"',
                        '#include "app_features.h"\n#define APP_FEATURE_HA_MQTT 0')
    code = code.replace('wifi_management_stop_user();',
                        'if (wifi_management_stop_user() != ESP_OK) {\n'
                        '            hub_model_toast("Wi-Fi stop failed");\n'
                        '            return;\n        }')
    page.write_text(code, encoding="utf8")
    wifi = dst / "components/cloud_wifi"
    with (wifi / "include/wifi_management.h").open("a", encoding="utf8") as f:
        f.write("\nesp_err_t wifi_management_stop_user(void);\n")
    with (wifi / "src/wifi_management.c").open("a", encoding="utf8") as f:
        f.write("""
esp_err_t wifi_management_stop_user(void)
{
    wifi_management_disconnect_user();
    if (!s_wifi_started) return ESP_OK;
    esp_err_t err = esp_wifi_stop();
    if (err == ESP_OK) s_wifi_started = false;
    return err;
}
""")

def apply_panel_runtime(dst):
    """Use the SmartWay idle policy and forward the vendor sensor samples."""
    patches = (
        ("main/hub_ui/core/hub_ui.c", "    hub_standby_init();",
         "    /* SmartWay owns the display inactivity policy. */"),
        ("main/gui/ui_bg_task.c",
         "    const int ti = (int)(c >= 0.0f ? (c + 0.5f) : (c - 0.5f));",
         "    extern void smartway_environment_sample(float temp_c, float humidity);\n"
         "    smartway_environment_sample(c, rh);\n"
         "    const int ti = (int)(c >= 0.0f ? (c + 0.5f) : (c - 0.5f));"),
    )
    for relative, original, replacement in patches:
        path = dst / relative
        source = path.read_text(encoding="utf8")
        if replacement in source:
            continue
        if source.count(original) != 1:
            raise RuntimeError(f"Unexpected Portworld source in {relative}")
        path.write_text(source.replace(original, replacement), encoding="utf8")
    apply_panel_ethernet(dst)


def apply_panel_ethernet(dst):
    """Adapt the Gen 1 CH390 transport for the SmartWay runtime."""
    path = dst / "components/board_bsp/src/board_ethernet_ch390.c"
    source = path.read_text(encoding="utf8")
    original = '''    if (!s_spi_mgmt_allow && !board_eth_heap_ok_for_spi_xfer()) {
        if (s_eth_started) {
            board_eth_soft_pause("int heap low");
        }
        return ESP_ERR_NO_MEM;
    }'''
    replacement = '''    if (!s_spi_mgmt_allow && !board_eth_heap_ok_for_spi_xfer()) {
        static bool logged_low_dma;
        if (!logged_low_dma) {
            logged_low_dma = true;
            ESP_LOGW(TAG, "CH390 low DMA heap; leaving Ethernet enabled");
        }
    }'''
    clock = "    .clock_speed_hz = CONFIG_BOARD_ETH_CH390_SPI_CLOCK_MHZ * 1000 * 1000,"
    safe_clock = (
        "    .clock_speed_hz = (CONFIG_BOARD_ETH_CH390_SPI_CLOCK_MHZ > 8 ? 8 :\n"
        "                       CONFIG_BOARD_ETH_CH390_SPI_CLOCK_MHZ) * 1000 * 1000,"
    )
    interrupt = '''    ch390_cfg.int_gpio_num = CONFIG_BOARD_ETH_CH390_INT_PIN;
#if CONFIG_BOARD_ETH_CH390_INT_PIN < 0
    ch390_cfg.poll_period_ms = CONFIG_BOARD_ETH_CH390_POLL_PERIOD_MS;
#else
    ESP_RETURN_ON_ERROR(board_eth_ensure_gpio_isr_service(), TAG, "GPIO ISR service");
#endif'''
    polling = '''    // Keep servicing the RX queue even if the board misses a CH390 interrupt.
    ch390_cfg.int_gpio_num = -1;
    ch390_cfg.poll_period_ms = CONFIG_BOARD_ETH_CH390_POLL_PERIOD_MS;'''
    # The vendor helper is only used when the driver consumes GPIO interrupts.
    unused_helper = "static esp_err_t board_eth_ensure_gpio_isr_service(void)"
    retained_helper = "static __attribute__((unused)) esp_err_t board_eth_ensure_gpio_isr_service(void)"
    # Portworld's Gen 2 driver reserves DMA buffers once at startup. Keep the
    # Gen 1 SPI command/address framing and expander chip select.
    dma_patches = (
        ("    SemaphoreHandle_t lock;\n} board_ch390_spi_ctx_t;",
         "    SemaphoreHandle_t lock;\n    uint8_t *tx_dma;\n    uint8_t *rx_dma;\n} board_ch390_spi_ctx_t;"),
        ('''    ctx->lock = xSemaphoreCreateMutex();
    if (ctx->lock == NULL) {
        spi_bus_remove_device(ctx->hdl);
        free(ctx);
        return NULL;
    }''',
         '''    ctx->lock = xSemaphoreCreateMutex();
    ctx->tx_dma = heap_caps_malloc(BOARD_ETH_SPI_MAX_XFER, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    ctx->rx_dma = heap_caps_malloc(BOARD_ETH_SPI_MAX_XFER, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!ctx->lock || !ctx->tx_dma || !ctx->rx_dma) {
        spi_bus_remove_device(ctx->hdl);
        if (ctx->lock) {
            vSemaphoreDelete(ctx->lock);
        }
        heap_caps_free(ctx->tx_dma);
        heap_caps_free(ctx->rx_dma);
        free(ctx);
        return NULL;
    }'''),
        ("    free(ctx);\n    return ESP_OK;",
         "    heap_caps_free(ctx->tx_dma);\n    heap_caps_free(ctx->rx_dma);\n    free(ctx);\n    return ESP_OK;"),
        ("    esp_err_t ret = board_io_expander_ch390_cs_set(true);",
         "    if (tx) {\n        memcpy(ctx->tx_dma, tx, len);\n    }\n\n"
         "    esp_err_t ret = board_io_expander_ch390_cs_set(true);"),
        ("        .tx_buffer = tx,\n        .rx_buffer = rx,",
         "        .tx_buffer = tx ? ctx->tx_dma : NULL,\n        .rx_buffer = rx ? ctx->rx_dma : NULL,"),
        ("    xSemaphoreGive(ctx->lock);\n    return ret;",
         "    if (ret == ESP_OK && rx) {\n        memcpy(rx, ctx->rx_dma, len);\n    }\n"
         "    xSemaphoreGive(ctx->lock);\n    return ret;"),
    )
    updated = source
    for before, after in ((original, replacement), (clock, safe_clock), (interrupt, polling),
                          (unused_helper, retained_helper), *dma_patches):
        if after in updated:
            continue
        if updated.count(before) != 1:
            raise RuntimeError("Unexpected Portworld CH390 SPI transfer code")
        updated = updated.replace(before, after)
    if updated != source:
        path.write_text(updated, encoding="utf8")
    synchronize_ch390(dst)


def synchronize_ch390(dst):
    """Serialize the single Gen 1 MAC's frame operations with RS485 bursts."""
    bsp = dst / "components/board_bsp"
    path = bsp / "src/board_ethernet_ch390.c"
    header = bsp / "include/board_ethernet_ch390.h"
    coexist = dst / "main/app/app_coexist.c"
    gate = '''// Shared by the MAC and RS485 even if UART starts before Ethernet.
static StaticSemaphore_t frame_storage;
static SemaphoreHandle_t frame_gate;
static portMUX_TYPE frame_init = portMUX_INITIALIZER_UNLOCKED;

void board_ch390_begin(void)
{
    portENTER_CRITICAL(&frame_init);
    if (!frame_gate) {
        frame_gate = xSemaphoreCreateRecursiveMutexStatic(&frame_storage);
    }
    portEXIT_CRITICAL(&frame_init);
    xSemaphoreTakeRecursive(frame_gate, portMAX_DELAY);
}

void board_ch390_end(void)
{
    xSemaphoreGiveRecursive(frame_gate);
}

// RX and TX call the SPI callbacks recursively. Release before stack delivery.
static esp_err_t (*raw_tx)(esp_eth_mac_t *, uint8_t *, uint32_t);
static esp_err_t (*raw_rx)(esp_eth_mac_t *, uint8_t *, uint32_t *);

static esp_err_t frame_tx(esp_eth_mac_t *mac, uint8_t *data, uint32_t len)
{
    board_ch390_begin();
    esp_err_t result = raw_tx(mac, data, len);
    board_ch390_end();
    return result;
}

static esp_err_t frame_rx(esp_eth_mac_t *mac, uint8_t *data, uint32_t *len)
{
    board_ch390_begin();
    esp_err_t result = raw_rx(mac, data, len);
    board_ch390_end();
    return result;
}

'''
    changes = {
        header: [("void board_ethernet_ch390_set_traffic_paused(bool paused);",
                  "void board_ch390_begin(void);\nvoid board_ch390_end(void);\n"
                  "void board_ethernet_ch390_set_traffic_paused(bool paused);")],
        path: [
            ('static const char *TAG = "board_eth";', gate + 'static const char *TAG = "board_eth";'),
            ("    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();",
             """    raw_tx = mac->transmit;
    raw_rx = mac->receive;
    mac->transmit = frame_tx;
    mac->receive = frame_rx;
    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();"""),
            ("    if (paused == s_eth_traffic_paused) {\n        return;",
             "    board_ch390_begin();\n    if (paused == s_eth_traffic_paused) {\n        board_ch390_end();\n        return;"),
            ("    board_eth_set_ch390_log_muted(paused);",
             "    board_eth_set_ch390_log_muted(paused);\n    board_ch390_end();"),
        ],
        coexist: [],
    }
    for args in ("value, NULL", "NULL, value"):
        call = f"board_ch390_spi_xfer(spi_ctx, cmd, addr, {args}, len);"
        changes[path].append(("    return " + call,
            "    board_ch390_begin();\n    esp_err_t result = " + call +
            "\n    board_ch390_end();\n    return result;"))
    for phase, flag, op in (("before", "true", "begin"), ("after", "false", "end")):
        start = f"void app_coexist_{phase}_rs485_burst(void)\n{{\n"
        changes[coexist].append((start + f"    board_ethernet_ch390_set_traffic_paused({flag});",
            start + f"#if CONFIG_BOARD_ETH_CH390_ENABLE\n    board_ch390_{op}();\n#endif"))
    for file, edits in changes.items():
        original = code = file.read_text(encoding="utf8")
        for old, new in edits:
            if new in code:
                continue
            if code.count(old) != 1:
                raise RuntimeError(f"Unexpected CH390 synchronization code in {file}: {old}")
            code = code.replace(old, new)
        if original != code:
            file.write_text(code, encoding="utf8")


def _panel_sensor_only(dst):
    """Keep the AHT20 sampling and retry policy without demo LVGL callbacks."""
    path = dst / "main/gui/ui_bg_task.c"
    source = path.read_text(encoding="utf8")
    if "smartway_environment_sample(c, rh);" not in source:
        raise RuntimeError("Prepare SmartWay sensor forwarding before startup")
    if "UI_BG_JOB_SAVE_TEMPS" not in source:
        return
    # The original queue only persisted temperatures for two demo pages.
    source = _cut(source, "#define UI_EXTRA_TEMP_NS", "static SemaphoreHandle_t s_i2c_mux;")
    source = _cut(source, "static int s_indoor_cached", "static TickType_t s_aht20_next_action;")
    if "ui_bg_indoor_lvgl_cb" in source:
        source = _cut(source, "static void ui_bg_indoor_lvgl_cb(", "static bool ui_bg_i2c_lock(")
    source = source.replace("static uint32_t s_drop_cnt;", "")
    source = source[:source.index("    const int ti =")] + """}

static void smartway_sensor_task(void *arg)
{
    while (!s_aht20_disabled) {
        ui_bg_aht20_poll();
        if (s_aht20_disabled) break;
        TickType_t wait = ui_bg_aht20_wait_ticks();
        vTaskDelay(wait ? wait : pdMS_TO_TICKS(50));
    }
    vSemaphoreDelete(s_i2c_mux);
    s_i2c_mux = NULL;
    vTaskDelete(NULL);
}
#endif

void ui_bg_task_init(void)
{
#if defined(CONFIG_AHT20_ENABLE) && CONFIG_AHT20_ENABLE
    s_i2c_mux = xSemaphoreCreateMutex();
    if (!s_i2c_mux || xTaskCreatePinnedToCore(smartway_sensor_task, "panel_sensor",
            UI_BG_TASK_STACK, NULL, lvgl_rt_ui_bg_task_priority(), NULL, 1) != pdPASS) {
        if (s_i2c_mux) vSemaphoreDelete(s_i2c_mux);
        s_i2c_mux = NULL;
        ESP_LOGE(TAG, "Could not start panel sensor task");
    }
#endif
}
"""
    path.write_text(source, encoding="utf8")


def _cut(source, begin, end, replacement=""):
    """Remove a known vendor block, retaining its end marker."""
    start = source.index(begin)
    stop = source.index(end, start + len(begin))
    return source[:start] + replacement + source[stop:]


def _panel_sources(dst):
    """Only build the drivers and theme helpers used by SmartWay."""
    cmake = dst / "main/CMakeLists.txt"
    code = cmake.read_text(encoding="utf8")
    if "app/app_bus_bridge.c" in code:
        code = _cut(code, "        # Peripherals / bus", "        # Board sensors",
                    "        app/app_beep.c\n")
        code = _cut(code, "# Hub UI: physical layout", "if(CONFIG_APP_USE_SPIFFS_UI_ASSETS)", """
list(APPEND MAIN_SRCS
        hub_ui/core/hub_ui.c
        hub_ui/core/hub_font.c
        hub_ui/core/hub_icons.c
        "${UI_DIR}/palette.c"
)
""")
        code = code.replace('        "fonts/lv_font_source_han_ambient_time_150.c"\n', '')
        cmake.write_text(code, encoding="utf8")

    # The demo's full-screen backgrounds are not SmartWay assets. Preserve
    # the original SPIFFS layout for the icon decoder and existing OTA users.
    project = dst / "CMakeLists.txt"
    code = project.read_text(encoding="utf8")
    old = "spiffs_create_partition_image(storage spiffs_image FLASH_IN_PROJECT)"
    if old in code:
        code = code.replace(old, """file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/spiffs_image/icons/nt"
     DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/smartway_assets/icons")
spiffs_create_partition_image(storage "${CMAKE_CURRENT_BINARY_DIR}/smartway_assets" FLASH_IN_PROJECT)""")
        project.write_text(code, encoding="utf8")


def _panel_network_only(dst):
    """SmartWay scans on demand and receives its clock from Home Assistant."""
    board = dst / "components/board_bsp/src/board_ethernet_ch390.c"
    code = board.read_text(encoding="utf8")
    if "ui_runtime_set_network_info(" in code:
        start = code.index("    uint8_t mac[6]", code.index("static void board_eth_got_ip_handler("))
        code = code[:start] + code[code.index("\n}", start):]
        board.write_text(code, encoding="utf8")

    wifi = dst / "components/cloud_wifi/src/wifi_management.c"
    code = wifi.read_text(encoding="utf8")
    if "static void wifi_scan_task(" not in code:
        return
    for begin, end in (
        ("/* esp_wifi_scan_get_ap_records()", "static const char *TAG"),
        ("typedef struct {\n    char mac[18];", "typedef enum {\n    WIFI_SM_IDLE"),
        ("static TaskHandle_t s_wifi_scan_task_handle", "static int s_retry_count"),
        ("static bool s_time_task_started", "static bool s_saved_has_cred"),
        ("static int s_wifi_dropdown_update_depth", "static SemaphoreHandle_t s_scan_mutex"),
        ("typedef struct {\n    char *options;", "static void wifi_reconnect_timer_cb"),
        ("        /* Wi-Fi not ready:", "        /* connect()"),
        ("            /* Clear About page", "            break;"),
        ("    if (esp_sntp_enabled())", "    if (s_reconnect_timer != NULL)"),
        ("    /* Keep scan task lower priority", "    return ESP_OK;"),
    ):
        code = _cut(code, begin, end)
    code = "".join(line for line in code.splitlines(True)
                   if not any(token in line for token in (
                       "wifi_post_status_to_ui(", "retry_ui =", "static bool s_background_scan",
                       '#include "gui_task.h"', '#include "wifi_ui_font.h"', '#include "ui_runtime.h"')))
    wifi.write_text(code, encoding="utf8")


def apply_panel_network_start(dst):
    """Set SmartWay network and serial startup policy for fresh and cached builds."""
    path = dst / "main/main.c"
    source = path.read_text(encoding="utf8")
    updated = source
    if "    app_ui_start();" in updated:
        updated = updated.replace("    app_ui_start();", """    /* SmartWay owns the screen. Only load shared Portworld widget resources. */
    hub_font_init();
    hub_ico_cache_init();
    if (disp) {
        const hub_palette_t *palette = hub_palette();
        lv_disp_set_theme(disp, lv_theme_default_init(
            disp, palette->accent, palette->alert, true, hub_font()));
        hub_apply_screen_bg(lv_scr_act());
    }""")
    if "    hub_ico_cache_init();" not in updated or "    panel_start();" not in updated:
        raise RuntimeError("Unexpected SmartWay dashboard startup")

    # Keep the board, LVGL first refresh, watchdog and networking. Do not start
    # the demo radio stack, dashboard queues, periodic heap logs or Modbus bridge.
    for begin, end, keep in (
        ("#if APP_FEATURE_BLE || APP_FEATURE_MESH", "#endif", ""),
        ("#if defined(CONFIG_APP_ENABLE_RS485) && CONFIG_APP_ENABLE_RS485 &&", "#endif", ""),
        ("    gui_task_init();", "    (void)app_health_monitor_start();",
         "    ui_bg_task_init(); /* AHT20 samples for SmartWay */"),
    ):
        while begin in updated:
            start = updated.index(begin)
            stop = updated.index(end, start) + len(end)
            updated = updated[:start] + keep + updated[stop:]
    if updated.count("    ui_bg_task_init();") != 1:
        raise RuntimeError("Missing sensor task")
    updated = updated.replace("    ui_assets_warm_spiffs_png_cache();", "")
    updated = updated.replace("#if defined(CONFIG_APP_USE_SPIFFS_UI_ASSETS) && CONFIG_APP_USE_SPIFFS_UI_ASSETS\n\n#endif\n", "")
    updated = updated.replace("    ESP_ERROR_CHECK(app_low_power_init());\n", "")
    _panel_sensor_only(dst)
    _panel_network_only(dst)
    _panel_sources(dst)
    original = "    ESP_ERROR_CHECK(wifi_management_start());\n    panel_start_mqtt();"
    replacement = (
        "    if (configured && *cfg_data.ssid) {\n"
        "        ESP_ERROR_CHECK(wifi_management_start());\n"
        "    }\n"
        "    panel_start_mqtt();"
    )
    if replacement not in updated:
        if updated.count(original) != 1:
            raise RuntimeError("Unexpected SmartWay network startup code")
        updated = updated.replace(original, replacement)
    if updated != source:
        path.write_text(updated, encoding="utf8")


if __name__ == "__main__":
    import sys
    apply(Path(sys.argv[1]))
