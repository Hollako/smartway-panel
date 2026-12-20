#pragma once
#include "nvs.h"
#include "esp_system.h"
#include "esp_mac.h"
#include "wifi_management.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "board_ethernet_ch390.h"
#include "app_beep.h"
#include <stdlib.h>

typedef struct {
    char ssid[32], wifi_key[64], id[25], ha[96], host[96], port[6], user[65], password[97];
} panel_settings;
static panel_settings cfg_data = { .port="1883" };
static panel_settings settings_draft;
static char VIEW[64], TOUCH[64], uri[128], client_id[40];
static lv_obj_t *panel_root, *dialog, *entry, *heading, *hint, *next_label;
static lv_obj_t *panel_box(void)
{
    lv_obj_t *box = lv_obj_create(lv_layer_top());
    lv_obj_set_size(box,480,480);
    lv_obj_center(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(box,0,0);
    lv_obj_set_style_border_width(box,0,0);
    lv_obj_set_style_radius(box,0,0);
    lv_obj_set_style_bg_opa(box,LV_OPA_COVER,0);
    lv_obj_set_style_bg_color(box,lv_color_hex(0x102136),0);
    lv_obj_set_style_text_color(box,lv_color_white(),0);
    return box;
}

static lv_obj_t *panel_action(lv_obj_t *parent, int x, int y, const char *text, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_size(b,200,52);
    lv_obj_set_pos(b,x,y);
    lv_obj_t *label = lv_label_create(b);
    lv_label_set_text(label,text);
    lv_obj_center(label);
    if (cb) lv_obj_add_event_cb(b,cb,LV_EVENT_CLICKED,NULL);
    return label;
}

static void dashboard_return_home(void);

static bool panel_wifi_ip(char *address, size_t length)
{
    esp_netif_t *wifi = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info;
    if (!wifi_management_is_connected() || !wifi ||
        esp_netif_get_ip_info(wifi,&info) != ESP_OK || !info.ip.addr)
        return false;
    snprintf(address,length,IPSTR,IP2STR(&info.ip));
    return true;
}

static bool panel_network_ip(char *address, size_t length)
{
    return (board_ethernet_ch390_link_up() && board_ethernet_ch390_get_ip(address,length)) ||
           panel_wifi_ip(address,length);
}

#include "update.h"
#include "setup_input.h"


#define FIELD(title,buf) { title, settings_draft.buf, sizeof(settings_draft.buf) }
static const struct { const char *title; char *value; size_t size; } fields[] = {
    FIELD("Wi-Fi name (optional)",ssid),
    FIELD("Wi-Fi password",wifi_key),
    FIELD("Panel ID",id),
    FIELD("Home Assistant IP or hostname",ha),
    FIELD("MQTT host (blank uses HA)",host),
    FIELD("MQTT port",port),
    FIELD("MQTT username",user),
    FIELD("MQTT password",password)
};
#undef FIELD
static int step;
static bool configured;
static void maintenance_open(lv_event_t *event);
static bool valid_field(int i, const char *s)
{
    const char *allowed="abcdefghijklmnopqrstuvwxyz0123456789_";
    if (i==2) return *s && strspn(s,allowed)==strlen(s);
    if (i==3 || i==4) return (*s || i==4) &&
        strspn(s,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")==strlen(s);
    if (i==5) return strspn(s,"0123456789")==strlen(s) && atoi(s)>0 && atoi(s)<=65535;
    return true;
}

static void show_field(void)
{
    ESP_LOGI("smartway","Setup step %d/8",step+1);
    lv_label_set_text_fmt(heading,"%d/8   %s",step+1,fields[step].title);
    lv_obj_clear_flag(setup_kb,LV_OBJ_FLAG_HIDDEN);
    lv_keyboard_set_mode(setup_kb,step>=3 && step<=5 ? LV_KEYBOARD_MODE_NUMBER : LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_obj_set_width(entry,step==0 ? 300 : 436);
    if (step==0) lv_obj_clear_flag(scan_button,LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(scan_button,LV_OBJ_FLAG_HIDDEN);
    lv_textarea_set_text(entry,"");
    lv_textarea_set_max_length(entry,fields[step].size-1);
    lv_textarea_set_password_mode(entry,step==1 || step==7);
    lv_textarea_set_text(entry,fields[step].value);
    lv_label_set_text(hint,step==0 ? "Leave blank for Ethernet only" :
        step==2 ? "Use lowercase letters, digits and underscores" :
        step==5 ? "Plain MQTT on a trusted LAN" : " ");
    lv_label_set_text(next_label,step==7 ? "Save and restart" : "Next");
}

static void setup_back(lv_event_t *e)
{
    if (step) {
        --step;
        if (step==1 && !*settings_draft.ssid) step=0;
        show_field();
    } else if (configured) {
        lv_obj_t *settings = dialog;
        dialog = NULL;
        lv_obj_del(settings);
        memset(&settings_draft, 0, sizeof(settings_draft));
        maintenance_open(NULL);
    }
}

static void setup_next(lv_event_t *e)
{
    const char *s=lv_textarea_get_text(entry);
    if (strlen(s)>=fields[step].size || !valid_field(step,s)) {
        lv_label_set_text(hint,"Check this value and try again");
        return;
    }
    if (step==0 && strcmp(s,settings_draft.ssid))
        memset(settings_draft.wifi_key,0,sizeof(settings_draft.wifi_key));
    strcpy(fields[step].value,s);
    if (step<7) {
        step += step==0 && !*settings_draft.ssid ? 2 : 1;
        show_field();
        return;
    }
    nvs_handle_t h;
    esp_err_t err=nvs_open("pw_panel",NVS_READWRITE,&h);
    if (err==ESP_OK) {
        err=nvs_set_blob(h,"settings_v1",&settings_draft,sizeof(settings_draft));
        if (err==ESP_OK) err=nvs_commit(h);
        nvs_close(h);
    }
    if (err==ESP_OK) esp_restart();
    lv_label_set_text(hint,"Could not save settings");
}

static void setup_open(lv_event_t *e)
{
    settings_draft = cfg_data;
    step=0;
    dialog=panel_box();
    heading=lv_label_create(dialog);
    lv_obj_set_pos(heading,22,20);
    entry=lv_textarea_create(dialog);
    lv_textarea_set_one_line(entry,true);
    lv_obj_set_width(entry,436);
    lv_obj_set_pos(entry,22,60);
    scan_button=lv_obj_get_parent(panel_action(dialog,334,56,LV_SYMBOL_WIFI " Scan",scan_open));
    lv_obj_set_width(scan_button,124);
    hint=lv_label_create(dialog);
    lv_obj_set_pos(hint,22,127);
    panel_action(dialog,22,163,"Back",setup_back);
    next_label=panel_action(dialog,258,163,"Next",setup_next);
    lv_obj_t *kb=setup_kb=lv_keyboard_create(dialog);
    setup_keymaps();
    lv_obj_add_event_cb(entry,keyboard_show,LV_EVENT_CLICKED,NULL);
    lv_obj_set_size(kb,480,244);
    lv_obj_align(kb,LV_ALIGN_BOTTOM_MID,0,0);
    lv_keyboard_set_textarea(kb,entry);
    lv_obj_add_event_cb(kb,setup_next,LV_EVENT_READY,NULL);
    lv_obj_add_event_cb(kb,keyboard_hide,LV_EVENT_CANCEL,NULL);
    show_field();
}

static void panel_connect_task(void *unused)
{
    for (int i=0;i<100 && !wifi_management_is_started();i++) vTaskDelay(pdMS_TO_TICKS(100));
    if (!wifi_management_is_started()) wifi_management_start();
    if (wifi_management_is_connected()) wifi_management_disconnect_user();
    vTaskDelay(pdMS_TO_TICKS(500));
    wifi_management_connect(cfg_data.ssid,cfg_data.wifi_key);
    // The vendor stops automatic reconnect after an authentication rejection.
    // Retry a few times during startup without interrupting an associated station.
    for (unsigned retry = 0; retry < 3 && !wifi_management_is_connected(); retry++) {
        vTaskDelay(pdMS_TO_TICKS(12000));
        wifi_ap_record_t ap;
        if (wifi_management_is_connected()) break;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) continue;
        ESP_LOGW("smartway", "Retrying startup Wi-Fi connection (%u/3)", retry + 1);
        wifi_management_connect(cfg_data.ssid,cfg_data.wifi_key);
    }
    vTaskDelete(NULL);
}

static bool setup_init(void)
{
    panel_root=panel_box();
    update_trial_begin();
    wifi_management_set_boot_auto_connect(false);
    nvs_handle_t h;
    size_t len=sizeof(cfg_data);
    if (nvs_open("pw_panel",NVS_READONLY,&h)==ESP_OK) {
        configured=nvs_get_blob(h,"settings_v1",&cfg_data,&len)==ESP_OK && len==sizeof(cfg_data);
        nvs_close(h);
    }
    if (!configured) {
        uint8_t mac[6];
        if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
            snprintf(cfg_data.id, sizeof(cfg_data.id), "panel_%02x%02x%02x%02x%02x%02x",
                     mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        }
        setup_open(NULL);
        return false;
    }
    esp_netif_t *ethernet = esp_netif_get_handle_from_ifkey("ETH_DEF");
    esp_netif_t *wifi = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    // Wi-Fi can be created later by the vendor task. Its ESP-IDF default priority is 100.
    if (ethernet)
        esp_netif_set_route_prio(ethernet,wifi ? esp_netif_get_route_prio(wifi)+1 : 101);
    if (*cfg_data.ssid) {
        xTaskCreate(panel_connect_task,"panel_wifi",4096,NULL,4,NULL);
    }
    snprintf(VIEW,sizeof(VIEW),"smartway/%s/view",cfg_data.id);
    snprintf(TOUCH,sizeof(TOUCH),"smartway/%s/touch",cfg_data.id);
    snprintf(client_id,sizeof(client_id),"sm43p-%s",cfg_data.id);
    snprintf(uri,sizeof(uri),"mqtt://%s:%s",*cfg_data.host ? cfg_data.host : cfg_data.ha,cfg_data.port);
    return true;
}

static void maintenance_close(lv_event_t *event)
{
    lv_obj_del(lv_event_get_user_data(event));
}

static void maintenance_settings(lv_event_t *event)
{
    maintenance_close(event);
    setup_open(NULL);
}

static void maintenance_update(lv_event_t *event)
{
    maintenance_close(event);
    update_open(NULL);
}

static void maintenance_test_sound(lv_event_t *event)
{
    (void)event;
    esp_err_t err = app_beep_pulse_n(2,100,120);
    if (err != ESP_OK) ESP_LOGW("smartway","Click sound test: %s",esp_err_to_name(err));
}

static void maintenance_open(lv_event_t *event)
{
    lv_obj_t *menu = panel_box();
    lv_obj_t *title = lv_label_create(menu);
    lv_label_set_text(title, "Maintenance");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_32, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 48);
    const char *labels[] = {"Settings", "Firmware update", "Test click sound", "Back"};
    lv_event_cb_t actions[] = {maintenance_settings, maintenance_update, maintenance_test_sound, maintenance_close};
    for (unsigned i = 0; i < sizeof(actions)/sizeof(actions[0]); i++) {
        lv_obj_t *label = panel_action(menu, 140, 135 + 75 * i, labels[i], NULL);
        lv_obj_add_event_cb(lv_obj_get_parent(label), actions[i], LV_EVENT_CLICKED, menu);
    }
}
