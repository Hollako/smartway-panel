"""Opt-in USB diagnostics. Run once on a prepared Gen 1 panel tree."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
board = root / "components/board_bsp/src/board_ethernet_ch390.c"
panel = root / "main/panel.h"
b, p = (f.read_text(encoding="utf8") for f in (board, panel))


def edit(code, marker, replacement):
    if code.count(marker) != 1:
        raise ValueError(marker)
    return code.replace(marker, replacement)


marker = "static esp_err_t frame_tx("
b = edit(b, marker, '''#include <stdatomic.h>
static atomic_uint rx_frames, tx_frames, rx_bad, tx_bad, spi_bad, polls, overflow;
static atomic_uint rx_tcp, tx_tcp, echo_in, echo_out, arp_in, arp_out;
static void count_frame(const uint8_t *data, uint32_t n, bool tx)
{
    if (tx) tx_frames++; else rx_frames++;
    if (n < 14 || data[12] != 8) return;
    if (data[13] == 6) {
        if (tx) arp_out++; else arp_in++;
        return;
    }
    if (data[13] || n < 35) return;
    if (data[23] == 6) {
        if (tx) tx_tcp++; else rx_tcp++;
    } else if (data[23] == 1 && data[14] == 0x45) {
        if (tx && data[34] == 0) echo_out++;
        if (!tx && data[34] == 8) echo_in++;
    }
}
void board_trace_report(void)
{
    ESP_LOGI("netdiag", "poll=%u ovf=%u spierr=%u rx/tx=%u/%u bad=%u/%u tcp=%u/%u echo=%u/%u arp=%u/%u",
        polls, overflow, spi_bad, rx_frames, tx_frames, rx_bad, tx_bad,
        rx_tcp, tx_tcp, echo_in, echo_out, arp_in, arp_out);
}

''' + marker)
for direction in ("tx", "rx"):
    marker = f"esp_err_t result = raw_{direction}(mac, data, len);"
    check = ("if (result != ESP_OK) tx_bad++; else count_frame(data, len, true);"
             if direction == "tx" else
             "if (result != ESP_OK) rx_bad++; else if (*len && *len <= 1536) count_frame(data, *len, false);")
    b = edit(b, marker, marker + "\n    " + check)
for args in ("value, NULL", "NULL, value"):
    marker = f"esp_err_t result = board_ch390_spi_xfer(spi_ctx, cmd, addr, {args}, len);"
    extra = "\n    if (result != ESP_OK) spi_bad++;"
    if args.startswith("NULL"):
        extra += """
    else if (addr == 0x7e && len == 1) {
        polls++;
        if (*(uint8_t *)value & 0x0c) overflow++;
    }"""
    b = edit(b, marker, marker + extra)

marker = "static void panel_event("
p = edit(p, marker, '''#include "esp_heap_caps.h"
extern void board_trace_report(void);
static atomic_uint diag_layout, diag_ui, diag_sender, diag_data, diag_pub, diag_pub_fail;
static unsigned diag_now(void) { return (unsigned)(esp_timer_get_time()/1000000)+1; }
static int diag_age(unsigned now, unsigned then) { return then ? (int)(now-then) : -1; }
static void diag_task(void *arg)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        unsigned now = diag_now();
        board_trace_report();
        char eth[16] = "", wifi[16] = "";
        board_ethernet_ch390_get_ip(eth,sizeof(eth));
        panel_wifi_ip(wifi,sizeof(wifi));
        esp_ip4_addr_t ip = {.addr=atomic_load(&mqtt_local_ip)};
        ESP_LOGI("netdiag","link=%d eth=%s wifi=%d mqtt=" IPSTR " gen=%u age_s(data/layout/ui/sender)=%d/%d/%d/%d pub=%u fail=%u dma=%u largest=%u",
            board_ethernet_ch390_link_up(),eth,!!*wifi,IP2STR(&ip),atomic_load(&connection),
            diag_age(now,diag_data),diag_age(now,diag_layout),diag_age(now,diag_ui),diag_age(now,diag_sender),
            diag_pub,diag_pub_fail,(unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA),
            (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA));
    }
}

''' + marker)
marker = "    esp_mqtt_event_handle_t received = ptr;"
p = edit(p, marker, marker + '''
    if (event == MQTT_EVENT_DATA) diag_data = diag_now();
    if (event == MQTT_EVENT_CONNECTED || event == MQTT_EVENT_DISCONNECTED ||
        event == MQTT_EVENT_BEFORE_CONNECT || event == MQTT_EVENT_SUBSCRIBED)
        ESP_LOGI("netdiag","mqtt_event=%d", (int)event);
    if (event == MQTT_EVENT_ERROR && received->error_handle)
        ESP_LOGW("netdiag","mqtt_error=%d errno=%d", (int)received->error_handle->error_type,
            received->error_handle->esp_transport_sock_errno);''')
for marker, prefix in [
    ("layout_stamp = snapshot->stamp;", "diag_layout = diag_now();"),
    ("bool fresh = panel_fresh(&layout_stamp);", "diag_ui = diag_now();"),
    ("        panel_send_telemetry();", "        diag_sender = diag_now();"),
    ("    ESP_ERROR_CHECK(esp_mqtt_client_start(broker));",
     '    if (xTaskCreate(diag_task,"netdiag",4096,NULL,3,NULL) != pdPASS) ESP_LOGE("netdiag","task failed");'),
]:
    p = edit(p, marker, prefix + "\n" + marker)
p = edit(p,"        last_publish = now;\n    }","        last_publish = now;\n        diag_pub++;\n    } else diag_pub_fail++;")
board.write_text(b, encoding="utf8")
panel.write_text(p, encoding="utf8")
