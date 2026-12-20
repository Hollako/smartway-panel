#pragma once

static lv_obj_t *setup_kb, *scan_button, *scan_box, *scan_status, *scan_list;

static void keyboard_hide(lv_event_t *e)
{
    lv_obj_add_flag(setup_kb,LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(hint,"Tap the field to show the keyboard");
}

static void keyboard_show(lv_event_t *e)
{
    if (lv_obj_has_flag(setup_kb,LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_clear_flag(setup_kb,LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(hint," ");
    }
}

static void setup_keymaps(void)
{
    static const char *number[]={
        "1","2","3",LV_SYMBOL_BACKSPACE,"\n",
        "4","5","6","abc","\n",
        "7","8","9",LV_SYMBOL_KEYBOARD,"\n",
        ".","0",LV_SYMBOL_LEFT,LV_SYMBOL_RIGHT,LV_SYMBOL_OK,""
    };
    static const lv_btnmatrix_ctrl_t nc[]={
        2,2,2,2, 2,2,2,LV_KEYBOARD_CTRL_BTN_FLAGS|2,
        2,2,2,LV_KEYBOARD_CTRL_BTN_FLAGS|2,
        2,2,1,1,LV_KEYBOARD_CTRL_BTN_FLAGS|2
    };
    // Keep punctuation available alongside the digits even after switching to abc.
    static const char *symbols[]={
        "1","2","3","4","5","6","7","8","9","0",LV_SYMBOL_BACKSPACE,"\n",
        "abc","+","&","/","*","=","%","!","?","#","<",">","\n",
        "\\","@","$","(",")","{","}","[","]",";","\"","'","\n",
        LV_SYMBOL_KEYBOARD,LV_SYMBOL_LEFT," ",".",LV_SYMBOL_RIGHT,LV_SYMBOL_OK,""
    };
    static const lv_btnmatrix_ctrl_t sc[]={
        1,1,1,1,1,1,1,1,1,1,2,
        LV_KEYBOARD_CTRL_BTN_FLAGS|2,1,1,1,1,1,1,1,1,1,1,1,
        1,1,1,1,1,1,1,1,1,1,1,1,
        LV_KEYBOARD_CTRL_BTN_FLAGS|2,2,4,2,2,LV_KEYBOARD_CTRL_BTN_FLAGS|2
    };
    lv_keyboard_set_map(setup_kb,LV_KEYBOARD_MODE_NUMBER,number,nc);
    lv_keyboard_set_map(setup_kb,LV_KEYBOARD_MODE_SPECIAL,symbols,sc);
}

#define SCAN_LIMIT 24
static wifi_ap_record_t networks[SCAN_LIMIT];
static atomic_int scan_count; // -1 running, -2 failed, otherwise ready

static void scan_task(void *unused)
{
    uint16_t count=SCAN_LIMIT;
    esp_err_t err=wifi_management_scan_blocking(networks,&count);
    ESP_LOGI("smartway","Wi-Fi scan %s, %u results",esp_err_to_name(err),err==ESP_OK ? count : 0);
    atomic_store(&scan_count,err==ESP_OK ? (int)count : -2);
    vTaskDelete(NULL);
}

static void scan_close(lv_event_t *e)
{
    lv_obj_del_async(scan_box);
    scan_box=NULL;
}

static void network_pick(lv_event_t *e)
{
    const char *ssid=lv_event_get_user_data(e);
    lv_textarea_set_text(entry,ssid);
    lv_label_set_text(hint,"Selected. Tap Next for the Wi-Fi password.");
    scan_close(NULL);
}

static void scan_poll(lv_timer_t *timer)
{
    int n=atomic_load(&scan_count);
    if (n==-1) return;
    lv_timer_del(timer);
    if (!dialog) return;
    lv_obj_clear_state(scan_button,LV_STATE_DISABLED);
    if (!scan_box) return;
    int shown=0;
    for (int i=0;i<n;i++) {
        const char *ssid=(const char *)networks[i].ssid;
        if (!*ssid || strlen(ssid)>=sizeof(cfg_data.ssid)) continue;
        bool duplicate=false;
        for (int j=0;j<i;j++)
            if (!strcmp(ssid,(const char *)networks[j].ssid)) duplicate=true;
        if (duplicate) continue;
        lv_obj_t *row=lv_list_add_btn(scan_list,LV_SYMBOL_WIFI,ssid);
        lv_obj_set_height(row,54);
        lv_obj_add_event_cb(row,network_pick,LV_EVENT_CLICKED,(void *)ssid);
        shown++;
    }
    lv_label_set_text(scan_status,n<0 ? "Scan failed. Close and retry." :
                      shown ? "Select a Wi-Fi network" : "No networks found. Try manual entry.");
}

static void scan_open(lv_event_t *e)
{
    if (scan_box || atomic_load(&scan_count)==-1) return;
    scan_box=panel_box();
    scan_status=lv_label_create(scan_box);
    lv_label_set_text(scan_status,"Scanning for Wi-Fi...");
    lv_obj_set_pos(scan_status,24,24);
    scan_list=lv_list_create(scan_box);
    lv_obj_set_pos(scan_list,20,60);
    lv_obj_set_size(scan_list,440,330);
    panel_action(scan_box,140,405,"Close",scan_close);
    lv_obj_add_state(scan_button,LV_STATE_DISABLED);
    atomic_store(&scan_count,-1);
    lv_timer_create(scan_poll,100,NULL);
    if (xTaskCreate(scan_task,"pw_scan",4608,NULL,3,NULL)!=pdPASS)
        atomic_store(&scan_count,-2);
}
