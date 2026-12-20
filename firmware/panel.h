#pragma once
#include "sdkconfig.h"
#include "esp_log.h"
#if !CONFIG_BOARD_ETH_CH390_CS_VIA_IO_EXPANDER || CONFIG_BOARD_ETH_CH390_INT_PIN != 6
#error "Expected Gen 1 CH390 wiring"
#endif
#if CONFIG_APP_FEATURE_MQTT || !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#error "Disable vendor MQTT and enable OTA rollback"
#endif
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdatomic.h>
#include "mqtt_client.h"
#include "esp_transport.h"
#include "lwip/sockets.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "cJSON.h"
#include "setup.h"
#include "remote_update.h"
static void set_fitted_text(lv_obj_t *label, const char *text, const lv_font_t *preferred,
                            lv_coord_t width, bool bold);
#include "panel_display.h"

#define WIDGET_COUNT 12
#define LAYOUT_BYTES 8192
#define TOKEN_BYTES 25
#define LAYOUT_DISPLAY_GRACE_US 6500000
#define PANEL_MESSAGE_FRESH_US 5500000
typedef struct {
    unsigned generation;
    int64_t received;
} panel_stamp;

typedef struct {
    panel_stamp stamp;
    char data[LAYOUT_BYTES];
} panel_layout;

typedef struct {
    panel_stamp stamp;
    char token[TOKEN_BYTES + 4];
} panel_touch;

typedef struct {
    panel_stamp stamp;
    bool on;
    unsigned brightness;
} display_command;

typedef struct {
    panel_stamp stamp;
    char payload[560];
} panel_telemetry;

static QueueHandle_t views, taps, display_commands, telemetry_out;
static atomic_uint connection; // Odd while connected.
static atomic_uint mqtt_local_ip;
static esp_mqtt_client_handle_t broker;
static char layout_topic[64], ready_topic[64], ota_topic[64];
static char display_set_topic[64], telemetry_topic[64];
static char availability_topic[64];
static bool boot_announced;
static panel_stamp layout_stamp;
static char applied_layout_revision[17];
static bool panel_fresh(const panel_stamp *stamp);
static void panel_click(lv_event_t *event);
static void panel_inline(lv_event_t *event);
static void panel_climate_cycle(lv_event_t *event);
static void panel_slider(lv_event_t *event);
static void panel_scene(lv_event_t *event);
static void navigate_area(lv_event_t *event);
#include "dashboard.h"
static char nav_tokens[HOME_SCENES_NAV + 1][TOKEN_BYTES];

typedef struct {
    char id[ROOM_PHOTO_ID_LENGTH];
    unsigned char pixels[ROOM_PHOTO_BYTES];
} room_photo;

static QueueHandle_t room_photos;
static char photo_topic[64];
static room_photo *incoming_photo;
static int photo_received;
static room_photo *area_photo_cache[HOME_AREA_COUNT];
static char prefetch_photo_ids[HOME_AREA_COUNT][ROOM_PHOTO_ID_LENGTH + 1];
static unsigned next_photo_slot;

static const unsigned char *cached_area_photo(const char *id)
{
    if (strlen(id) != ROOM_PHOTO_ID_LENGTH) return NULL;
    for (unsigned i = 0; i < HOME_AREA_COUNT; i++) {
        if (area_photo_cache[i] && !memcmp(area_photo_cache[i]->id, id, ROOM_PHOTO_ID_LENGTH))
            return area_photo_cache[i]->pixels;
    }
    return NULL;
}

static bool should_cache_photo(const room_photo *photo, bool active)
{
    if (active && !home_visible) return true;
    for (unsigned i = 0; i < HOME_AREA_COUNT; i++) {
        if (!memcmp(prefetch_photo_ids[i], photo->id, ROOM_PHOTO_ID_LENGTH)) return true;
    }
    return false;
}

static void receive_room_photo(esp_mqtt_event_handle_t event)
{
    if (!event->current_data_offset) {
        free(incoming_photo);
        incoming_photo = NULL;
        photo_received = 0;
        if (event->retain || event->total_data_len != sizeof(room_photo)) return;
        incoming_photo = heap_caps_malloc(sizeof(room_photo), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!incoming_photo) return;
    if (event->current_data_offset != photo_received || event->data_len <= 0 ||
        event->data_len > sizeof(room_photo) - photo_received) {
        free(incoming_photo);
        incoming_photo = NULL;
        return;
    }
    memcpy((uint8_t *)incoming_photo + photo_received, event->data, event->data_len);
    photo_received += event->data_len;
    if (photo_received == sizeof(room_photo)) {
        unsigned char digest[32];
        char hash[65];
        if (mbedtls_sha256(incoming_photo->pixels, ROOM_PHOTO_BYTES, digest, 0) == 0) {
            digest_text(digest, hash);
            if (!memcmp(incoming_photo->id, hash, ROOM_PHOTO_ID_LENGTH) &&
                xQueueSend(room_photos, &incoming_photo, 0) == pdPASS) {
                incoming_photo = NULL;
                return;
            }
        }
        free(incoming_photo);
        incoming_photo = NULL;
    }
}

static void panel_event(void *arg, esp_event_base_t base, int32_t event, void *ptr)
{
    esp_mqtt_event_handle_t received = ptr;
    if (event == MQTT_EVENT_CONNECTED) {
        struct sockaddr_in local = {0};
        socklen_t local_len = sizeof(local);
        esp_transport_handle_t transport = esp_mqtt_client_get_transport(received->client,"mqtt");
        int socket = transport ? esp_transport_get_socket(transport) : -1;
        atomic_store(&mqtt_local_ip,socket >= 0 &&
            getsockname(socket,(struct sockaddr *)&local,&local_len) == 0 && local.sin_family == AF_INET
            ? local.sin_addr.s_addr : 0);
        atomic_fetch_add(&connection, 1);
        esp_mqtt_client_subscribe(broker, layout_topic, 0);
        esp_mqtt_client_subscribe(broker, ota_topic, 0);
        esp_mqtt_client_subscribe(broker, display_set_topic, 0);
        esp_mqtt_client_subscribe(broker, photo_topic, 0);
        esp_mqtt_client_publish(broker, availability_topic, "online", 0, 1, 1);
        const bool reconnecting = boot_announced;
        if (!boot_announced) {
            esp_ota_img_states_t state;
            bool trial = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
                         state == ESP_OTA_IMG_PENDING_VERIFY;
            char boot[128];
            snprintf(boot, sizeof(boot), "{\"boot\":true,\"firmware\":%u,\"confirmed\":%s,\"reset_reason\":%d}",
                     firmware_sequence(), trial ? "false" : "true", (int)esp_reset_reason());
            boot_announced = esp_mqtt_client_publish(broker, ready_topic, boot, 0, 1, 0) >= 0;
        }
        esp_mqtt_client_publish(broker, ready_topic, reconnecting ? "refresh" : "start", 0, 1, 0);
    } else if (event == MQTT_EVENT_DISCONNECTED) {
        atomic_store(&mqtt_local_ip,0);
        free(incoming_photo);
        incoming_photo = NULL;
        if (atomic_load(&connection) & 1) atomic_fetch_add(&connection, 1);
    } else if (event == MQTT_EVENT_DATA &&
               ((received->current_data_offset && incoming_photo) ||
                (!received->current_data_offset && received->topic_len == strlen(photo_topic) &&
                 !memcmp(received->topic,photo_topic,received->topic_len)))) {
        receive_room_photo(received);
    } else if (event == MQTT_EVENT_DATA && !received->retain &&
               received->topic_len == strlen(display_set_topic) &&
               !memcmp(received->topic,display_set_topic,received->topic_len) &&
               received->data_len == received->total_data_len &&
               received->data_len > 0 && received->data_len < 128) {
        cJSON *request = cJSON_ParseWithLength(received->data,received->data_len);
        const cJSON *on = cJSON_GetObjectItemCaseSensitive(request,"on");
        const cJSON *level = cJSON_GetObjectItemCaseSensitive(request,"brightness");
        if (cJSON_IsBool(on) && (!level || (cJSON_IsNumber(level) && level->valueint >= 1 &&
            level->valueint <= 255 && level->valuedouble == level->valueint))) {
            display_command command = {
                .stamp = {atomic_load(&connection),esp_timer_get_time()},
                .on = cJSON_IsTrue(on),
                .brightness = level ? (unsigned)level->valueint : 0,
            };
            xQueueOverwrite(display_commands,&command);
        }
        cJSON_Delete(request);
    } else if (event == MQTT_EVENT_DATA && !received->retain &&
               received->topic_len == strlen(ota_topic) &&
               !memcmp(received->topic, ota_topic, received->topic_len) &&
               received->data_len == received->total_data_len && received->data_len > 0) {
        remote_update_offer(received->data, received->data_len);
    } else if (event == MQTT_EVENT_DATA && !received->retain &&
               received->topic_len == strlen(layout_topic) &&
               !memcmp(received->topic, layout_topic, received->topic_len) &&
               received->data_len == received->total_data_len &&
               received->data_len > 0 && received->data_len < LAYOUT_BYTES) {
        static panel_layout incoming;
        incoming.stamp = (panel_stamp){atomic_load(&connection), esp_timer_get_time()};
        memcpy(incoming.data, received->data, received->data_len);
        incoming.data[received->data_len] = '\0';
        xQueueOverwrite(views, &incoming);
    }
}

static bool panel_fresh(const panel_stamp *stamp)
{
    return (stamp->generation & 1) && stamp->generation == atomic_load(&connection) &&
           esp_timer_get_time() - stamp->received < PANEL_MESSAGE_FRESH_US;
}

static void panel_send_telemetry(void)
{
    static panel_telemetry status;
    static char payload[sizeof(status.payload) + 144];
    static unsigned last_target, last_percent;
    static int last_phase;
    static int64_t last_publish;
    bool updated = xQueueReceive(telemetry_out,&status,0) == pdPASS;
    unsigned generation = atomic_load(&connection);
    if (!(generation & 1) || status.stamp.generation != generation) return;

    unsigned target = atomic_load(&remote_ota_sequence);
    unsigned percent = atomic_load(&remote_ota_percent);
    int phase = atomic_load(&remote_ota_state);
    int64_t now = esp_timer_get_time();
    // Flash writes can delay LVGL. Send progress directly from the update task.
    bool progress = phase != last_phase || target != last_target ||
        (phase == REMOTE_DOWNLOADING && percent != last_percent &&
         (percent == 100 || now - last_publish >= 250000));
    if (!progress && (!updated || !panel_fresh(&status.stamp))) return;

    const char *const phases[] = {"idle", "downloading", "rebooting", "failed"};
    snprintf(payload,sizeof(payload),"%s,\"ota_target\":%u,\"ota_phase\":\"%s\",\"ota_percent\":%u,\"ota_error\":\"%s\"}",
             status.payload,target,phases[phase],percent,
             phase == REMOTE_FAILED ? esp_err_to_name(atomic_load(&remote_ota_error)) : "");
    int qos = progress && (phase == REMOTE_REBOOTING || phase == REMOTE_FAILED) ? 1 : 0;
    if (esp_mqtt_client_publish(broker,telemetry_topic,payload,0,qos,0) >= 0) {
        last_target = target;
        last_percent = percent;
        last_phase = phase;
        last_publish = now;
    }
}

static void panel_sender(void *unused)
{
    panel_touch tap;
    for (;;) {
        if (xQueueReceive(taps, &tap, pdMS_TO_TICKS(100)) && panel_fresh(&tap.stamp)) {
            display_click();
            esp_mqtt_client_publish(broker, TOUCH, tap.token, 0, 0, 0);
        }
        panel_send_telemetry();
        remote_release release;
        // This task already has an internal stack before MQTT starts.
        if (xQueueReceive(remote_update_requests, &release, 0))
            remote_update_run(&release, panel_send_telemetry);
    }
}

static bool send_touch(char *token)
{
    if (!*token || !panel_fresh(&layout_stamp)) return false;
    panel_touch tap = { .stamp = layout_stamp };
    snprintf(tap.token,sizeof(tap.token),"%s",token);
    return xQueueSend(taps, &tap, 0) == pdPASS;
}

static void panel_click(lv_event_t *event)
{
    unsigned index = (uintptr_t)lv_event_get_user_data(event);
    unsigned slot = index / 3;
    if (send_touch(tiles[slot].tokens[index % 3])) disable_tile(slot);
}

static lv_obj_t *scene_dialog, *scene_dialog_text, *scene_save_button, *scene_close_label;
static unsigned scene_save_index;
static char scene_save_id[TOKEN_BYTES], scene_pending_token[TOKEN_BYTES];
static uint32_t scene_pending_since;

static void close_scene_dialog(lv_event_t *event)
{
    lv_obj_del(scene_dialog);
    scene_dialog = NULL;
    scene_pending_token[0] = '\0';
}

static void scene_dialog_result(const char *message)
{
    scene_pending_token[0] = '\0';
    lv_label_set_text(scene_dialog_text, message);
    lv_obj_add_flag(scene_save_button, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(scene_close_label, "Close");
}

static void confirm_scene_save(lv_event_t *event)
{
    struct scene_button *scene = &scene_buttons[scene_save_index];
    if (!scene->save[0] || strcmp(scene->save_id, scene_save_id)) {
        scene_dialog_result("This preset is no longer available.");
        return;
    }
    if (!send_touch(scene->save)) {
        scene_dialog_result("Home Assistant is offline. Try again when connected.");
        return;
    }
    memcpy(scene_pending_token, scene->save, sizeof(scene_pending_token));
    scene->save[0] = '\0';
    scene_pending_since = lv_tick_get();
    lv_label_set_text(scene_dialog_text, "Saving current lighting...");
    lv_obj_add_flag(scene_save_button, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(scene_close_label, "Close");
}

static void panel_scene(lv_event_t *event)
{
    unsigned index = (uintptr_t)lv_event_get_user_data(event);
    struct scene_button *scene = &scene_buttons[index];
    if (scene_dialog) return;
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED) {
        scene->pressed_at = lv_tick_get();
        return;
    }
    if (code == LV_EVENT_PRESSING) {
        lv_indev_t *input = lv_indev_get_act();
        if (lv_tick_elaps(scene->pressed_at) < SCENE_HOLD_MS ||
            (input && lv_indev_get_scroll_obj(input))) return;
        if (!scene->save[0] || !scene->save_id[0] || !panel_fresh(&layout_stamp)) return;
        if (input) lv_indev_wait_release(input);
        scene_save_index = index;
        memcpy(scene_save_id, scene->save_id, sizeof(scene_save_id));
        scene_dialog = panel_box();
        scene_dialog_text = dashboard_label(scene_dialog, "", &widget_bold_22, LV_ALIGN_TOP_MID, 0, 108);
        lv_obj_set_width(scene_dialog_text, 416);
        lv_obj_set_style_text_align(scene_dialog_text, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text_fmt(scene_dialog_text, "Save current lighting to\n%s?", lv_label_get_text(scene->label));
        scene_close_label = panel_action(scene_dialog, 22, 292, "Cancel", close_scene_dialog);
        scene_save_button = lv_obj_get_parent(panel_action(scene_dialog, 258, 292, "Save", confirm_scene_save));
        return;
    }
    if (code != LV_EVENT_CLICKED || !send_touch(scene->token)) return;
    scene->token[0] = '\0';
    set_enabled(scene->button, scene->save[0]);
}

static void send_climate_choice(unsigned index, unsigned button, lv_obj_t *control)
{
    unsigned slot = index/AC_GROUPS, group = index%AC_GROUPS;
    if (!panel_fresh(&layout_stamp) || !tiles[slot].inline_tokens[group][0] || button >= AC_CHOICES) return;
    panel_touch tap = { .stamp = layout_stamp };
    snprintf(tap.token,sizeof(tap.token),"%s:%u",tiles[slot].inline_tokens[group],button);
    if (xQueueSend(taps,&tap,0)==pdPASS) {
        tiles[slot].inline_tokens[group][0] = '\0';
        set_enabled(control,false);
    }
}

static void panel_inline(lv_event_t *event)
{
    lv_obj_t *matrix = lv_event_get_target(event);
    send_climate_choice((uintptr_t)lv_event_get_user_data(event),lv_btnmatrix_get_selected_btn(matrix),matrix);
}

static void panel_climate_cycle(lv_event_t *event)
{
    unsigned index = (uintptr_t)lv_event_get_user_data(event);
    send_climate_choice(index,tiles[index/AC_GROUPS].cycle_next[index%AC_GROUPS],lv_event_get_target(event));
}

static void panel_slider(lv_event_t *event)
{
    unsigned slot = (uintptr_t)lv_event_get_user_data(event);
    if (!panel_fresh(&layout_stamp) || !tiles[slot].level_token[0]) return;
    unsigned level = (unsigned)lv_slider_get_value(lv_event_get_target(event));
    panel_touch tap = { .stamp = layout_stamp };
    snprintf(tap.token,sizeof(tap.token),"%s:%u",tiles[slot].level_token,level <= 100 ? level : 100);
    if (xQueueSend(taps,&tap,0)==pdPASS) disable_tile(slot);
}

static void navigate_area(lv_event_t *event)
{
    unsigned index = (uintptr_t)lv_event_get_user_data(event);
    if (!send_touch(nav_tokens[index])) return;
    memset(nav_tokens, 0, sizeof(nav_tokens));
    for (unsigned slot = 0; slot < WIDGET_COUNT; slot++) disable_tile(slot);
    for (unsigned i = 0; i < 2; i++) set_enabled(nav_buttons[i], false);
    set_enabled(home_button, false);
    set_enabled(home_scenes_button, false);
    for (unsigned i = 0; i < HOME_AREA_COUNT; i++) set_enabled(home_tiles[i].button, false);
    for (unsigned i = 0; scene_buttons && i < SCENE_COUNT; i++)
        if (scene_buttons[i].button) set_enabled(scene_buttons[i].button, false);
}

static void dashboard_return_home(void)
{
    if (home_button && !home_visible && nav_tokens[2][0])
        lv_event_send(home_button, LV_EVENT_CLICKED, NULL);
}

static const char *json_text(const cJSON *object, const char *key)
{
    const char *value = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(object, key));
    return value ? value : "";
}

static void set_token(char token[TOKEN_BYTES], const char *value)
{
    token[0] = '\0';
    if (value && strlen(value) == TOKEN_BYTES - 1)
        memcpy(token, value, TOKEN_BYTES);
}

static bool expand_home_icon(unsigned char *pixels, const unsigned char *mask)
{
    bool changed = false;
    const unsigned row_bytes = HOME_ICON_SIZE / 4;
    for (unsigned i = 0; i < MDI_ICON_BYTES; i++) {
        unsigned char packed = mask[i];
        unsigned char left = (packed & 0xc0) | ((packed >> 2) & 0x30) |
                             ((packed >> 2) & 0x0c) | ((packed >> 4) & 0x03);
        unsigned char right = ((packed << 4) & 0xc0) | ((packed << 2) & 0x30) |
                              ((packed << 2) & 0x0c) | (packed & 0x03);
        unsigned offset = i / (row_bytes / 2) * row_bytes * 2 + i % (row_bytes / 2) * 2;
        if (pixels[offset] == left && pixels[offset + 1] == right) continue;
        pixels[offset] = pixels[offset + row_bytes] = left;
        pixels[offset + 1] = pixels[offset + row_bytes + 1] = right;
        changed = true;
    }
    return changed;
}

static bool apply_icon_mask(lv_obj_t *image, const lv_img_dsc_t *source,
                            unsigned char *pixels, const char *encoded)
{
    unsigned char mask[HOME_ICON_BYTES];
    size_t size = 0;
    bool large = source->header.w == HOME_ICON_SIZE;
    bool visible = pixels && *encoded && !mbedtls_base64_decode(mask, large ? sizeof(mask) : MDI_ICON_BYTES,
                       &size, (const unsigned char *)encoded, strlen(encoded)) &&
                   (size == MDI_ICON_BYTES || (large && size == HOME_ICON_BYTES));
    bool changed = false;
    if (visible && large && size == MDI_ICON_BYTES) {
        changed = expand_home_icon(pixels, mask);
    } else if (visible && memcmp(mask, pixels, size)) {
        memcpy(pixels, mask, size);
        changed = true;
    }
    if (changed) {
        lv_img_cache_invalidate_src(source);
        lv_obj_invalidate(image);
    }
    home_visibility(image, visible);
    return visible;
}

static void apply_layout(const panel_layout *snapshot)
{
    cJSON *root = cJSON_Parse(snapshot->data);
    const cJSON *widgets = cJSON_GetObjectItemCaseSensitive(root, "widgets");
    if (!cJSON_IsArray(widgets) || cJSON_GetArraySize(widgets) > WIDGET_COUNT) {
        cJSON_Delete(root);
        return;
    }
    const cJSON *timeout = cJSON_GetObjectItemCaseSensitive(root,"screen_off_seconds");
    const cJSON *areas = cJSON_GetObjectItemCaseSensitive(root, "areas");
    const cJSON *columns = cJSON_GetObjectItemCaseSensitive(root, "home_columns");
    home_visible = cJSON_IsArray(areas) && cJSON_IsNumber(columns) &&
                   (columns->valueint == 2 || columns->valueint == 3);
    const char *photo_id = json_text(root, "photo");
    bool photo_changed = strcmp(wanted_photo, photo_id) != 0;
    expect_dashboard_photo(photo_id, home_visible ? NULL : cached_area_photo(photo_id));
    bool theme_changed = apply_dashboard_theme(json_text(root,"theme"));
    const cJSON *click_sound = cJSON_GetObjectItemCaseSensitive(root,"click_sound");
    if (cJSON_IsBool(click_sound)) display_set_click_sound(cJSON_IsTrue(click_sound));
    if (cJSON_IsNumber(timeout) && timeout->valueint >= 0 &&
        timeout->valuedouble == timeout->valueint)
        display_set_timeout((uint32_t)timeout->valueint);
    const cJSON *saver = cJSON_GetObjectItemCaseSensitive(root,"screensaver");
    unsigned delay, seconds;
    if (ota_number(saver,"delay",5,86400,&delay) && ota_number(saver,"clock",0,86399,&seconds)) {
        const char *mode = json_text(saver,"mode");
        enum saver_mode selected = !strcmp(mode,"digital") ? SAVER_DIGITAL :
                                   !strcmp(mode,"analog") ? SAVER_ANALOG : SAVER_OFF;
        configure_screensaver(selected,delay,seconds,!strcmp(json_text(saver,"clock_format"),"12h"));
        configure_screensaver_weather(json_text(saver,"weather"),json_text(saver,"temperature"),
                                      json_text(saver,"weather_icon"));
    }

    static char area_id[128];
    const char *new_area = json_text(root, "id");
    bool changed = strcmp(new_area, area_id) != 0;
    if (changed) snprintf(area_id, sizeof(area_id), "%s", new_area);
    bool has_area_icon = apply_icon_mask(area_icon, &area_icon_mask, area_icon_pixels,
                                        json_text(root, "area_icon"));
    int title_inset = has_area_icon ? HOME_ICON_SIZE + 10 : 0;
    lv_obj_align(area_title, LV_ALIGN_TOP_LEFT, 24 + title_inset, 16);
    const bool scenes_page = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "scenes_page"));
    const char *home_token = json_text(root, "home");
    const char *previous_token = json_text(root, "prev");
    set_token(nav_tokens[2], scenes_page && !*home_token ? previous_token : home_token);
    set_token(nav_tokens[0], scenes_page ? "" : previous_token);
    set_token(nav_tokens[1], json_text(root, "next"));
    int nav_offset = HEADER_NAV_RIGHT;
    for (int i = 1; i >= 0; i--) {
        bool available = !home_visible && nav_tokens[i][0];
        home_visibility(nav_buttons[i], available);
        set_enabled(nav_buttons[i], available);
        if (available) {
            lv_obj_align(nav_buttons[i], LV_ALIGN_TOP_RIGHT, nav_offset, HEADER_NAV_TOP);
            nav_offset -= 64;
        }
    }

    unsigned totals[WIDGET_NONE] = {0}, positions[WIDGET_NONE] = {0};
    for (const cJSON *item=widgets->child; item; item=item->next) {
        enum widget_kind type = widget_kind_for(json_text(item,"kind"));
        if (type != WIDGET_NONE) totals[widget_tab(type)]++;
    }
    const cJSON *widget = widgets->child;
    for (unsigned slot = 0; slot < WIDGET_COUNT; slot++) {
        if (!widget) {
            tiles[slot].kind = WIDGET_NONE;
            disable_tile(slot);
            continue;
        }
        const cJSON *buttons = cJSON_GetObjectItemCaseSensitive(widget, "buttons");
        const cJSON *labels = cJSON_GetObjectItemCaseSensitive(widget, "labels");
        const cJSON *inline_controls = cJSON_GetObjectItemCaseSensitive(widget,"choices");
        const cJSON *readings = cJSON_GetObjectItemCaseSensitive(widget,"readings");
        const cJSON *dial = cJSON_GetObjectItemCaseSensitive(readings,"dial");
        for (unsigned i=0; i<AC_GROUPS; i++) {
            const cJSON *control = cJSON_GetArrayItem(inline_controls,i);
            set_token(tiles[slot].inline_tokens[i],json_text(control,"token"));
        }
        const char *remote_labels[3];
        for (unsigned i = 0; i < 3; i++)
            set_token(tiles[slot].tokens[i], cJSON_GetStringValue(cJSON_GetArrayItem(buttons, i)));
        for (unsigned i = 0; i < 3; i++) {
            const char *label = cJSON_GetStringValue(cJSON_GetArrayItem(labels, i));
            remote_labels[i] = label ? label : "";
        }
        set_token(tiles[slot].level_token, json_text(widget, "level_request"));
        enum widget_kind type = widget_kind_for(json_text(widget,"kind"));
        enum widget_kind tab = widget_tab(type);
        const cJSON *level = cJSON_GetObjectItemCaseSensitive(widget,"level");
        int value = cJSON_IsNumber(level) && level->valueint >=0 && level->valueint <=100 ?
                    level->valueint : 0;
        unsigned index = tab == WIDGET_NONE ? 0 : positions[tab]++;
        show_widget(slot,type,json_text(widget,"label"),json_text(widget,"state"),remote_labels,
                    tab == WIDGET_NONE ? 0 : totals[tab],index,
                    cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(widget,"on")),
                    cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(widget,"vertical")),value,inline_controls,
                    json_text(readings,"room"),json_text(readings,"humidity"),json_text(readings,"setpoint"),
                    cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(readings,"last")),
                    json_text(readings,"mode"),cJSON_IsNumber(dial) ? dial->valueint : -1,theme_changed);
        if (type != WIDGET_NONE) apply_widget_icon(slot,json_text(widget,"mdi"));
        widget = widget->next;
    }

    const cJSON *scenes = cJSON_GetObjectItemCaseSensitive(root, "scenes");
    const unsigned previous_scene_count = scene_count;
    const int available_scenes = cJSON_GetArraySize(scenes);
    const int visible_scenes = available_scenes < SCENE_COUNT ? available_scenes : SCENE_COUNT;
    const int button_width = scenes_page ? SCENE_PAGE_BUTTON_WIDTH : SCENE_BUTTON_WIDTH;
    const int button_height = scenes_page ? SCENE_PAGE_BUTTON_HEIGHT : 58;
    const int gap = scenes_page ? SCENE_PAGE_GAP : SCENE_BUTTON_GAP;
    const int scene_step = button_width + gap;
    scene_count = 0;
    for (unsigned i = 0; scene_buttons && i < SCENE_COUNT; i++) {
        const cJSON *scene = cJSON_GetArrayItem(scenes, i);
        if (scene && !scene_buttons[i].button) create_scene_button(i);
        lv_obj_t *button = scene_buttons[i].button;
        if (!button) continue;
        home_visibility(button, scene != NULL);
        set_token(scene_buttons[i].token, json_text(scene, "token"));
        set_token(scene_buttons[i].save, json_text(scene, "save"));
        set_token(scene_buttons[i].save_id, json_text(scene, "save_id"));
        set_enabled(button, scene_buttons[i].token[0] || scene_buttons[i].save[0]);
        if (!scene) continue;
        const int row = scenes_page ? i / SCENE_PAGE_COLUMNS : 0;
        const int row_start = row * SCENE_PAGE_COLUMNS;
        const int remaining = visible_scenes - row_start;
        const int row_count = scenes_page && remaining > SCENE_PAGE_COLUMNS ? SCENE_PAGE_COLUMNS : remaining;
        const int row_width = row_count * scene_step - gap;
        const int left = row_width < SCENE_ROW_WIDTH ? (SCENE_ROW_WIDTH - row_width) / 2 : 0;
        lv_obj_set_size(button, button_width, button_height);
        lv_obj_align(button, LV_ALIGN_TOP_LEFT, left + (i - row_start) * scene_step,
                     4 + row * (button_height + gap));
        lv_obj_set_y(scene_buttons[i].icon, scenes_page ? 16 : 6);
        lv_obj_set_y(scene_buttons[i].fallback, scenes_page ? 19 : 9);
        lv_obj_set_y(scene_buttons[i].label, scenes_page ? -13 : -6);
        scene_count++;
        set_fitted_text(scene_buttons[i].label, json_text(scene, "name"),
                        scenes_page ? &widget_bold_22 : &widget_bold_16, button_width - 10, true);
        set_scene_highlight(&scene_buttons[i],
                            cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(scene, "matched")), theme_changed);
        bool has_icon = apply_icon_mask(scene_buttons[i].icon, &scene_buttons[i].mask,
                                       scene_buttons[i].pixels, json_text(scene, "icon"));
        home_visibility(scene_buttons[i].fallback, !has_icon);
    }
    if (scene_row) {
        lv_obj_set_height(scene_row, scenes_page ? 366 : SCENE_ROW_HEIGHT);
        lv_obj_align(scene_row, LV_ALIGN_TOP_MID, 0, scenes_page ? 86 : DASHBOARD_HEADER_HEIGHT);
        lv_obj_set_scroll_dir(scene_row, scenes_page ? LV_DIR_VER : LV_DIR_HOR);
        if (changed || previous_scene_count != scene_count)
            lv_obj_scroll_to(scene_row, 0, 0, LV_ANIM_OFF);
    }
    if (scene_dialog && scene_pending_token[0]) {
        const cJSON *feedback = cJSON_GetObjectItemCaseSensitive(root, "scene_feedback");
        const char *reply = cJSON_GetStringValue(cJSON_GetArrayItem(feedback, 0));
        const char *message = cJSON_GetStringValue(cJSON_GetArrayItem(feedback, 1));
        if (reply && message && !strcmp(reply, scene_pending_token)) {
            if (cJSON_IsTrue(cJSON_GetArrayItem(feedback, 2))) close_scene_dialog(NULL);
            else scene_dialog_result(message);
        }
    }
    update_tabs(changed);
    if (changed) lv_label_set_text(empty_label, scenes_page ? "Add scenes in Panel Manager" :
                                   "Add widgets in Panel Manager");
    home_visibility(home_button, nav_tokens[2][0]);
    set_enabled(home_button, nav_tokens[2][0]);
    if (nav_tokens[2][0]) lv_obj_align(home_button, LV_ALIGN_TOP_RIGHT, nav_offset, HEADER_NAV_TOP);
    int title_width = 456 + nav_offset - title_inset;
    if (nav_tokens[2][0]) title_width -= 60;
    set_token(nav_tokens[HOME_SCENES_NAV], home_visible ? json_text(root, "scenes_shortcut") : "");
    const bool show_scene_shortcut = nav_tokens[HOME_SCENES_NAV][0];
    home_visibility(home_scenes_button, show_scene_shortcut);
    set_enabled(home_scenes_button, show_scene_shortcut);
    if (show_scene_shortcut) {
        title_width -= 60;
        const bool has_icon = apply_icon_mask(home_scenes_icon, &home_scenes_mask, home_scenes_pixels,
                                              json_text(root, "scenes_shortcut_icon"));
        home_visibility(home_scenes_fallback, !has_icon);
    }
    set_fitted_text(area_title, json_text(root, "name"), &lv_font_montserrat_32, title_width, false);
    home_visibility(tab_row, !home_visible && !scenes_page);
    home_visibility(widget_grid, !home_visible && !scenes_page);
    if (home_visible) home_visibility(empty_label, false);
    home_visibility(home_grid, home_visible);
    home_visibility(dashboard_header, !home_visible);
    expect_home_header(home_visible ? json_text(root, "home_header") : wanted_home_photo);
    if (home_visible) {
        bool resize_photos = false;
        if (changed) lv_obj_scroll_to_y(home_grid, 0, LV_ANIM_OFF);
        for (unsigned i = 0; i < HOME_AREA_COUNT; i++) {
            const cJSON *room = cJSON_GetArrayItem(areas, i);
            const char *prefetch_id = json_text(room, "photo_id");
            prefetch_photo_ids[i][0] = '\0';
            if (strlen(prefetch_id) == ROOM_PHOTO_ID_LENGTH &&
                strspn(prefetch_id, "0123456789abcdef") == ROOM_PHOTO_ID_LENGTH)
                memcpy(prefetch_photo_ids[i], prefetch_id, ROOM_PHOTO_ID_LENGTH + 1);
            set_token(nav_tokens[i + 3], json_text(room, "token"));
            lv_obj_t *button = home_tiles[i].button;
            home_visibility(button, room != NULL);
            if (!room) continue;
            set_enabled(button, nav_tokens[i + 3][0]);
            unsigned width = columns->valueint == 2 ? HOME_TILE_WIDE : HOME_TILE_NARROW;
            if (home_tiles[i].width != width) {
                home_tiles[i].width = width;
                lv_obj_set_width(button, width);
                resize_photos = true;
            }
            set_fitted_text(home_tiles[i].title, json_text(room, "name"), &lv_font_montserrat_18,
                            width - 18, false);
            home_tiles[i].has_photo = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(room, "photo"));
            home_tiles[i].has_icon = apply_icon_mask(home_tiles[i].icon, &home_tiles[i].mask,
                                                    home_tiles[i].icon_pixels, json_text(room, "icon"));
            bool showing_photo = home_tiles[i].has_photo && home_tiles[i].photo.data &&
                                 *wanted_photo && !strcmp(wanted_photo, shown_photo);
            home_visibility(home_tiles[i].icon, home_tiles[i].has_icon && !showing_photo);
            home_visibility(home_tiles[i].fallback, !home_tiles[i].has_icon && !showing_photo);
        }
        if (changed || photo_changed || resize_photos) refresh_home_photos();
    }
    const char *revision = json_text(root,"layout_revision");
    if (strlen(revision) == 16 && strspn(revision,"0123456789abcdef") == 16)
        memcpy(applied_layout_revision,revision,sizeof(applied_layout_revision));
    else applied_layout_revision[0] = '\0';
    layout_stamp = snapshot->stamp;
    cJSON_Delete(root);
}

static void report_telemetry(bool ha_receiving)
{
    static unsigned prior_generation;
    static int64_t previous;
    static bool prior_ha_receiving;
    static char prior_revision[sizeof(applied_layout_revision)];
    unsigned generation = atomic_load(&connection);
    int64_t now = esp_timer_get_time();
    if (!(generation&1) || (generation==prior_generation && !display_state_changed &&
                            ha_receiving == prior_ha_receiving &&
                            !strcmp(prior_revision,applied_layout_revision) &&
                            now-previous<5000000)) return;
    panel_telemetry status = { .stamp = {generation,now} };
    char cached[HOME_AREA_COUNT * (ROOM_PHOTO_ID_LENGTH + 1)] = "";
    size_t cached_length = 0;
    for (unsigned i = 0; i < HOME_AREA_COUNT; i++) {
        if (!area_photo_cache[i]) continue;
        if (cached_length) cached[cached_length++] = ',';
        memcpy(cached + cached_length, area_photo_cache[i]->id, ROOM_PHOTO_ID_LENGTH);
        cached_length += ROOM_PHOTO_ID_LENGTH;
    }
    float temp, humidity;
    char ethernet[16] = "", wifi[16] = "", mqtt_ip[16] = "";
    if (board_ethernet_ch390_link_up()) board_ethernet_ch390_get_ip(ethernet,sizeof(ethernet));
    panel_wifi_ip(wifi,sizeof(wifi));
    esp_ip4_addr_t local = {.addr=atomic_load(&mqtt_local_ip)};
    if (local.addr) snprintf(mqtt_ip,sizeof(mqtt_ip),IPSTR,IP2STR(&local));
    const char *active = !*mqtt_ip ? "" : !strcmp(mqtt_ip,ethernet) ? "ethernet" :
                         !strcmp(mqtt_ip,wifi) ? "wifi" : "";
    unsigned brightness = display_is_on ? (brightness_percent()*255+50)/100 : 0;
    int length = snprintf(status.payload,sizeof(status.payload),
                 "{\"on\":%s,\"brightness\":%u,\"ha_receiving\":%s,\"firmware\":%u,"
                 "\"confirmed\":%s,\"photo\":\"%s\",\"home_photo\":\"%s\","
                 "\"layout_revision\":\"%s\",\"cached_photos\":\"%s\","
                 "\"ethernet_ip\":\"%s\",\"wifi_ip\":\"%s\",\"active_network\":\"%s\",\"mqtt_ip\":\"%s\"",
                 display_is_on ? "true" : "false",brightness,ha_receiving ? "true" : "false",
                 firmware_sequence(),trial_timer ? "false" : "true",shown_photo,shown_home_photo,
                 applied_layout_revision,cached,ethernet,wifi,active,mqtt_ip);
    if (length < 0 || (size_t)length >= sizeof(status.payload)) return;
    if (display_environment(&temp,&humidity))
        snprintf(status.payload+length,sizeof(status.payload)-length,
                 ",\"temperature\":%.2f,\"humidity\":%.2f",temp,humidity);
    xQueueOverwrite(telemetry_out,&status);
    previous = now;
    prior_generation = generation;
    prior_ha_receiving = ha_receiving;
    memcpy(prior_revision,applied_layout_revision,sizeof(prior_revision));
    display_state_changed = false;
}

static void panel_tick(lv_timer_t *timer)
{
    display_command command;
    if (xQueueReceive(display_commands,&command,0) && panel_fresh(&command.stamp))
        display_control(command.on,command.brightness);
    display_idle_tick();
    remote_update_tick();
    static panel_layout snapshot;
    if (xQueueReceive(views, &snapshot, 0) && panel_fresh(&snapshot.stamp))
        apply_layout(&snapshot);
    room_photo *photo;
    if (xQueueReceive(room_photos, &photo, 0)) {
        if (home_visible && *wanted_home_photo && !memcmp(photo->id, wanted_home_photo, ROOM_PHOTO_ID_LENGTH))
            show_home_header(photo->pixels);
        bool active = *wanted_photo && !memcmp(photo->id, wanted_photo, ROOM_PHOTO_ID_LENGTH);
        if (active) {
            show_dashboard_photo(photo->pixels);
            refresh_home_photos();
        }
        char id[ROOM_PHOTO_ID_LENGTH + 1] = {0};
        memcpy(id, photo->id, ROOM_PHOTO_ID_LENGTH);
        if (should_cache_photo(photo, active) && !cached_area_photo(id)) {
            free(area_photo_cache[next_photo_slot]);
            area_photo_cache[next_photo_slot] = photo;
            next_photo_slot = (next_photo_slot + 1) % HOME_AREA_COUNT;
        } else free(photo);
    }
    bool fresh = panel_fresh(&layout_stamp);
    char ip[16];
    bool network = panel_network_ip(ip,sizeof(ip));
    update_trial_check(fresh && network);
    // Keep the last rendered layout through two missed HA heartbeats. Touch
    // handlers and OTA verification still use the shorter freshness limit.
    bool layout_recent = layout_stamp.received &&
        esp_timer_get_time() - layout_stamp.received < LAYOUT_DISPLAY_GRACE_US;
    const char *status = fresh || layout_recent ? "" :
        (atomic_load(&connection) & 1) ? "HA offline" : network ? "MQTT offline" : "Network offline";
    if (!layout_recent && strcmp(lv_label_get_text(connection_label), status)) {
        for (unsigned slot = 0; slot < WIDGET_COUNT; slot++) {
            disable_tile(slot);
            if (is_compact_power_tile(tiles[slot].kind) && tiles[slot].on)
                paint_compact_power_state(slot,false);
            if (tiles[slot].kind == WIDGET_FAN) {
                lv_obj_add_flag(tiles[slot].actions[0],LV_OBJ_FLAG_HIDDEN);
                lv_obj_add_flag(tiles[slot].actions[2],LV_OBJ_FLAG_HIDDEN);
            }
            if (tiles[slot].kind == WIDGET_CLIMATE) {
                set_text(tiles[slot].climate_room,"--");
                set_text(tiles[slot].climate_humidity,"--");
                set_text(tiles[slot].state,"--");
                set_text(tiles[slot].climate_target_caption,"Unavailable");
                set_climate_dial(slot,-1,panel_palette()->t3);
            } else set_text(tiles[slot].state, "Unavailable");
        }
        for (unsigned i = 0; i < 2; i++) set_enabled(nav_buttons[i], false);
        set_enabled(home_button, false);
        for (unsigned i = 0; i < HOME_AREA_COUNT; i++) set_enabled(home_tiles[i].button, false);
        set_enabled(home_scenes_button, false);
        for (unsigned i = 0; scene_buttons && i < SCENE_COUNT; i++)
            if (scene_buttons[i].button) set_enabled(scene_buttons[i].button, false);
    }
    set_text(connection_label, status);
    if (scene_dialog && scene_pending_token[0] && lv_tick_elaps(scene_pending_since) > 10000)
        scene_dialog_result("No save response from Home Assistant.");
    report_telemetry(fresh);
}

// Call while the vendor LVGL lock is held.
static void panel_start(void)
{
    ESP_LOGI("smartway", "Gen 1 area dashboard starting");
    if (!setup_init()) { startup_logo(false); return; }
    snprintf(layout_topic, sizeof(layout_topic), "smartway/%s/layout", cfg_data.id);
    snprintf(ready_topic, sizeof(ready_topic), "smartway/%s/ready", cfg_data.id);
    snprintf(ota_topic, sizeof(ota_topic), "smartway/%s/ota", cfg_data.id);
    snprintf(display_set_topic,sizeof(display_set_topic),"smartway/%s/display/set",cfg_data.id);
    snprintf(telemetry_topic,sizeof(telemetry_topic),"smartway/%s/telemetry",cfg_data.id);
    snprintf(availability_topic,sizeof(availability_topic),"smartway/%s/availability",cfg_data.id);
    snprintf(photo_topic,sizeof(photo_topic),"smartway/%s/photo",cfg_data.id);
    static StaticQueue_t layout_queue;
    // Keep the layout payload out of the internal DMA heap needed by Wi-Fi.
    uint8_t *layout_storage = heap_caps_malloc(sizeof(panel_layout), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    views = layout_storage ? xQueueCreateStatic(1, sizeof(panel_layout), layout_storage, &layout_queue) : NULL;
    taps = xQueueCreate(WIDGET_COUNT, sizeof(panel_touch));
    display_commands = xQueueCreate(1,sizeof(display_command));
    telemetry_out = xQueueCreate(1,sizeof(panel_telemetry));
    room_photos = xQueueCreate(1,sizeof(room_photo *));
    remote_update_requests = xQueueCreate(1,sizeof(remote_release));
    ESP_ERROR_CHECK(views && taps && display_commands && telemetry_out && room_photos &&
                    remote_update_requests ? ESP_OK : ESP_ERR_NO_MEM);
    load_dashboard_theme();
    dashboard();
    startup_logo(true);
    display_init();
    lv_timer_create(panel_tick, 100, NULL);
}

static void panel_start_mqtt(void)
{
    if (!configured) return;
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = uri,
        .credentials.client_id = client_id,
        .credentials.username = cfg_data.user,
        .credentials.authentication.password = cfg_data.password,
        .session.disable_clean_session = false,
        .session.keepalive = 15,
        .session.last_will.topic = availability_topic,
        .session.last_will.msg = "offline",
        .session.last_will.msg_len = sizeof("offline") - 1,
        .session.last_will.qos = 1,
        .session.last_will.retain = true,
        .network.reconnect_timeout_ms = 3000,
        .buffer.size = LAYOUT_BYTES + 256,
        .buffer.out_size = 1024,
    };
    broker = esp_mqtt_client_init(&cfg);
    ESP_ERROR_CHECK(broker ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(broker, ESP_EVENT_ANY_ID, panel_event, NULL));
    ESP_ERROR_CHECK(xTaskCreate(panel_sender, "panel_tx", 5632, NULL, 4, NULL) == pdPASS ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(esp_mqtt_client_start(broker));
}
