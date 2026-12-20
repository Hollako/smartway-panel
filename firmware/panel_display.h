#pragma once
#include <limits.h>
#include <math.h>
#include "hub_font.h"
#include "withthewind_board_lvgl_init.h"

static lv_obj_t *sleep_shield;
static uint32_t display_timeout_seconds;
static unsigned display_brightness = 255;
static bool display_is_on = true;
static bool display_state_changed = true;
static atomic_bool click_sound_enabled = true;

enum saver_mode {SAVER_OFF, SAVER_DIGITAL, SAVER_ANALOG};
static enum saver_mode saver_mode;
static uint32_t saver_delay_seconds = 15;
static int64_t saver_clock_at;
static unsigned saver_clock_seconds;
enum { MDI_ICON_BYTES = 144, MDI_ICON_BASE64_LENGTH = 192, WEATHER_ICON_SIZE = 48 };
static bool saver_twelve_hour, saver_has_weather_icon;
static char saver_weather[193], saver_temperature[97];
static unsigned char saver_weather_pixels[WEATHER_ICON_SIZE * WEATHER_ICON_SIZE];
static char saver_weather_encoded[MDI_ICON_BASE64_LENGTH + 1];
static const lv_img_dsc_t saver_weather_image = {
    .header = {.cf = LV_IMG_CF_ALPHA_8BIT, .w = WEATHER_ICON_SIZE, .h = WEATHER_ICON_SIZE},
    .data_size = sizeof(saver_weather_pixels),
    .data = saver_weather_pixels,
};
static lv_obj_t *saver_overlay, *saver_time, *saver_period, *saver_hands[2];
static lv_obj_t *saver_weather_row, *saver_icon, *saver_temperature_label, *saver_conditions;
static lv_point_t saver_points[2][2];
static unsigned saver_drawn_minute;

static void dismiss_screensaver(void)
{
    if (!saver_overlay) return;
    lv_obj_del_async(saver_overlay);
    saver_overlay = NULL;
}

static void screensaver_touch(lv_event_t *event)
{
    lv_indev_t *input = lv_indev_get_act();
    if (input) lv_indev_wait_release(input);
    dismiss_screensaver();
    lv_disp_trig_activity(lv_disp_get_default());
}

static void configure_screensaver(enum saver_mode mode, unsigned delay, unsigned seconds,
                                  bool twelve_hour)
{
    if (saver_mode != mode || saver_delay_seconds != delay) {
        dismiss_screensaver();
        saver_mode = mode;
        saver_delay_seconds = delay;
        lv_disp_trig_activity(lv_disp_get_default());
    }
    saver_clock_seconds = seconds;
    saver_clock_at = esp_timer_get_time();
    if (saver_twelve_hour != twelve_hour) saver_drawn_minute = UINT_MAX;
    saver_twelve_hour = twelve_hour;
}

static unsigned weather_mask_alpha(const unsigned char *mask, unsigned x, unsigned y)
{
    return ((mask[y * 6 + x / 4] >> (6 - 2 * (x % 4))) & 3u) * 85u;
}

static void enlarge_weather_icon(const unsigned char *mask)
{
    for (unsigned y = 0; y < WEATHER_ICON_SIZE; y++) {
        unsigned top = y / 2;
        unsigned bottom = top + (y % 2 && top < 23);
        for (unsigned x = 0; x < WEATHER_ICON_SIZE; x++) {
            unsigned left = x / 2;
            unsigned right = left + (x % 2 && left < 23);
            saver_weather_pixels[y * WEATHER_ICON_SIZE + x] =
                (weather_mask_alpha(mask, left, top) + weather_mask_alpha(mask, right, top) +
                 weather_mask_alpha(mask, left, bottom) + weather_mask_alpha(mask, right, bottom)) / 4;
        }
    }
}

static void configure_screensaver_weather(const char *weather, const char *temperature,
                                          const char *icon)
{
    snprintf(saver_weather, sizeof(saver_weather), "%s", weather);
    snprintf(saver_temperature, sizeof(saver_temperature), "%s", temperature);
    if (!strcmp(saver_weather_encoded, icon)) return;
    unsigned char mask[MDI_ICON_BYTES];
    size_t used = 0;
    saver_has_weather_icon = strlen(icon) == MDI_ICON_BASE64_LENGTH &&
        mbedtls_base64_decode(mask, sizeof(mask), &used,
                              (const unsigned char *)icon, MDI_ICON_BASE64_LENGTH) == 0 &&
        used == sizeof(mask);
    if (saver_has_weather_icon) enlarge_weather_icon(mask);
    snprintf(saver_weather_encoded, sizeof(saver_weather_encoded), "%s", saver_has_weather_icon ? icon : "");
    lv_img_cache_invalidate_src(&saver_weather_image);
    if (saver_overlay) lv_obj_invalidate(saver_icon);
}

static lv_obj_t *screensaver_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return label;
}

static lv_obj_t *screensaver_row(lv_coord_t y)
{
    lv_obj_t *row = lv_obj_create(saver_overlay);
    lv_obj_remove_style_all(row);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 10, 0);
    lv_obj_align(row, LV_ALIGN_CENTER, 0, y);
    return row;
}

static void show_screensaver(void)
{
    saver_overlay = panel_box();
    lv_obj_set_style_bg_color(saver_overlay, lv_color_hex(0x0a1019), 0);
    lv_obj_add_flag(saver_overlay, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(saver_overlay, screensaver_touch, LV_EVENT_PRESSED, NULL);
    saver_time = NULL;
    saver_period = NULL;
    const lv_color_t clock_color = lv_color_hex(0xe2e8f0);
    if (saver_mode == SAVER_DIGITAL) {
        saver_time = screensaver_label(saver_overlay, hub_font_clock_xl(), clock_color);
        lv_obj_align(saver_time, LV_ALIGN_CENTER, 0, -50);
        saver_period = screensaver_label(saver_overlay, &lv_font_montserrat_24, clock_color);
    } else {
        lv_obj_t *face = lv_obj_create(saver_overlay);
        lv_obj_remove_style_all(face);
        lv_obj_clear_flag(face, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(face, 300, 300);
        lv_obj_align(face, LV_ALIGN_CENTER, 0, -43);
        lv_obj_set_style_radius(face, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(face, 2, 0);
        lv_obj_set_style_border_color(face, lv_color_hex(0x334155), 0);
        const char *const marks[] = {"12", "3", "6", "9"};
        const lv_coord_t offsets[4][2] = {{0,-122}, {122,0}, {0,122}, {-122,0}};
        for (unsigned i = 0; i < 4; i++) {
            lv_obj_t *label = screensaver_label(face, &lv_font_montserrat_24, clock_color);
            lv_label_set_text(label, marks[i]);
            lv_obj_align(label, LV_ALIGN_CENTER, offsets[i][0], offsets[i][1]);
        }
        for (unsigned i = 0; i < 2; i++) {
            saver_hands[i] = lv_line_create(face);
            lv_obj_clear_flag(saver_hands[i], LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_line_width(saver_hands[i], i ? 3 : 5, 0);
            lv_obj_set_style_line_rounded(saver_hands[i], true, 0);
            lv_obj_set_style_line_color(saver_hands[i], i ? lv_color_hex(0x8fb8ed) : clock_color, 0);
        }
    }
    saver_weather_row = screensaver_row(saver_time ? 30 : 139);
    saver_icon = lv_img_create(saver_weather_row);
    lv_obj_clear_flag(saver_icon, LV_OBJ_FLAG_CLICKABLE);
    lv_img_set_src(saver_icon, &saver_weather_image);
    lv_obj_set_style_img_recolor(saver_icon, lv_color_hex(0xe6f1ff), 0);
    lv_obj_set_style_img_recolor_opa(saver_icon, LV_OPA_COVER, 0);
    saver_temperature_label = screensaver_label(saver_weather_row, &lv_font_montserrat_24, clock_color);
    saver_conditions = screensaver_label(saver_overlay, &lv_font_montserrat_18, lv_color_hex(0xaebdd0));
    lv_obj_set_width(saver_conditions, 420);
    lv_obj_set_style_text_align(saver_conditions, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(saver_conditions, LV_ALIGN_CENTER, 0, saver_time ? 73 : 181);
    saver_drawn_minute = UINT_MAX;
}

static void refresh_screensaver(void)
{
    unsigned elapsed = (esp_timer_get_time() - saver_clock_at) / 1000000;
    unsigned minute = ((saver_clock_seconds + elapsed) / 60) % 1440;
    if (minute != saver_drawn_minute) {
        saver_drawn_minute = minute;
        if (saver_time) {
            unsigned hour = minute / 60;
            if (saver_twelve_hour) {
                lv_label_set_text_fmt(saver_time, "%u:%02u", (hour + 11) % 12 + 1, minute % 60);
                lv_label_set_text(saver_period, hour < 12 ? "AM" : "PM");
                lv_obj_clear_flag(saver_period, LV_OBJ_FLAG_HIDDEN);
                lv_obj_update_layout(saver_overlay);
                lv_obj_align_to(saver_period, saver_time, LV_ALIGN_OUT_RIGHT_BOTTOM, 10, -3);
            } else {
                lv_label_set_text_fmt(saver_time, "%02u:%02u", hour, minute % 60);
                lv_obj_add_flag(saver_period, LV_OBJ_FLAG_HIDDEN);
            }
        } else {
            const unsigned turns[] = {minute % 720, minute % 60};
            const unsigned periods[] = {720, 60};
            const unsigned lengths[] = {76, 112};
            for (unsigned i = 0; i < 2; i++) {
                float angle = turns[i] * 6.2831853f / periods[i];
                saver_points[i][0] = (lv_point_t){148, 148};
                saver_points[i][1] = (lv_point_t){
                    148 + (lv_coord_t)lroundf(sinf(angle) * lengths[i]),
                    148 - (lv_coord_t)lroundf(cosf(angle) * lengths[i]),
                };
                lv_line_set_points(saver_hands[i], saver_points[i], 2);
            }
        }
    }
    const char *weather = elapsed < 600 ? saver_weather : "";
    const char *temperature = elapsed < 600 ? saver_temperature : "";
    set_fitted_text(saver_conditions, weather, &lv_font_montserrat_18, 420, false);
    if (strcmp(lv_label_get_text(saver_temperature_label), temperature))
        lv_label_set_text(saver_temperature_label, temperature);
    if (*weather && saver_has_weather_icon) lv_obj_clear_flag(saver_icon, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(saver_icon, LV_OBJ_FLAG_HIDDEN);
    if (*temperature || (*weather && saver_has_weather_icon))
        lv_obj_clear_flag(saver_weather_row, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(saver_weather_row, LV_OBJ_FLAG_HIDDEN);
}

static portMUX_TYPE environment_lock = portMUX_INITIALIZER_UNLOCKED;
static float panel_temperature, panel_humidity;
static int64_t environment_sample_time;

/* Called by the existing Portworld AHT20 task after a successful sample. */
void smartway_environment_sample(float temp_c, float humidity)
{
    if (!isfinite(temp_c) || temp_c < -40 || temp_c > 85 ||
        !isfinite(humidity) || humidity < 0 || humidity > 100) return;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&environment_lock);
    panel_temperature = temp_c;
    panel_humidity = humidity;
    environment_sample_time = now;
    portEXIT_CRITICAL(&environment_lock);
}

static bool display_environment(float *temp, float *humidity)
{
    portENTER_CRITICAL(&environment_lock);
    *temp = panel_temperature;
    *humidity = panel_humidity;
    int64_t time = environment_sample_time;
    portEXIT_CRITICAL(&environment_lock);
    return time && esp_timer_get_time() - time < 35000000;
}

static void display_write_setting(const char *key, uint32_t value)
{
    nvs_handle_t handle;
    if (nvs_open("pw_panel", NVS_READWRITE, &handle) != ESP_OK) return;
    if (nvs_set_u32(handle,key,value) == ESP_OK) nvs_commit(handle);
    nvs_close(handle);
}

static void display_click(void)
{
    if (atomic_load(&click_sound_enabled)) (void)app_beep_pulse(60);
}

static void display_set_click_sound(bool enabled)
{
    if (atomic_exchange(&click_sound_enabled, enabled) != enabled)
        display_write_setting("click_sound", enabled ? 1 : 0);
}

static int brightness_percent(void)
{
    unsigned percent = (display_brightness * 100 + 127) / 255;
    return board_backlight_clamp_percent(percent ? percent : 1);
}

static void display_wake(void)
{
    if (!display_is_on && board_backlight_set(brightness_percent()) != ESP_OK) return;
    if (!display_is_on) display_state_changed = true;
    display_is_on = true;
    dismiss_screensaver();
    if (sleep_shield) {
        lv_obj_del_async(sleep_shield);
        sleep_shield = NULL;
    }
    lv_disp_trig_activity(lv_disp_get_default());
}

static void wake_touch(lv_event_t *event)
{
    lv_indev_t *input = lv_indev_get_act();
    if (input) lv_indev_wait_release(input);
    display_wake();
}

static void display_sleep(void)
{
    if (!display_is_on || board_backlight_off() != ESP_OK) return;
    dismiss_screensaver();
    sleep_shield = panel_box();
    lv_obj_set_style_bg_opa(sleep_shield, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(sleep_shield, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(sleep_shield, wake_touch, LV_EVENT_PRESSED, NULL);
    display_is_on = false;
    display_state_changed = true;
}

static void display_set_timeout(uint32_t seconds)
{
    if (seconds == display_timeout_seconds || seconds > 86400 || (seconds && seconds < 15)) return;
    display_timeout_seconds = seconds;
    display_write_setting("screen_off", seconds);
    if (!seconds && !display_is_on) display_wake();
    else lv_disp_trig_activity(lv_disp_get_default());
}

static void display_control(bool on, unsigned brightness)
{
    if (on) {
        unsigned previous = display_brightness;
        if (brightness) display_brightness = brightness;
        if (display_is_on && brightness && board_backlight_set(brightness_percent()) != ESP_OK) {
            display_brightness = previous;
            return;
        }
        display_wake();
        if (!display_is_on) {
            display_brightness = previous;
            return;
        }
        if (previous != display_brightness) {
            display_write_setting("display_level", display_brightness);
            display_state_changed = true;
        }
    } else if (!atomic_load(&ota_partition_busy)) {
        display_sleep();
    }
}

static void display_init(void)
{
    nvs_handle_t handle;
    uint8_t vendor_brightness = 100;
    if (nvs_open("hub_ui", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle,"bright",&vendor_brightness);
        nvs_close(handle);
    }
    if (vendor_brightness && vendor_brightness <= 100)
        display_brightness = (vendor_brightness * 255 + 50) / 100;
    if (nvs_open("pw_panel", NVS_READONLY, &handle) == ESP_OK) {
        uint32_t value;
        if (nvs_get_u32(handle,"screen_off",&value) == ESP_OK && value >= 15 && value <= 86400)
            display_timeout_seconds = value;
        if (nvs_get_u32(handle,"display_level",&value) == ESP_OK && value > 0 && value <= 255)
            display_brightness = value;
        if (nvs_get_u32(handle,"click_sound",&value) == ESP_OK && value <= 1)
            atomic_store(&click_sound_enabled,value != 0);
        nvs_close(handle);
    }
    board_backlight_set(brightness_percent());
    lv_disp_trig_activity(lv_disp_get_default());
}

static void display_idle_tick(void)
{
    if (atomic_load(&ota_partition_busy)) {
        dismiss_screensaver();
        if (!display_is_on) display_wake();
        return;
    }
    lv_disp_t *display = lv_disp_get_default();
    if (!display || !display_is_on) return;
    lv_obj_t *top = lv_obj_get_child(lv_layer_top(),-1);
    if (top != panel_root && top != saver_overlay) return;
    uint32_t idle = lv_disp_get_inactive_time(display);
    if (display_timeout_seconds && idle >= display_timeout_seconds * 1000u) {
        display_sleep();
    } else if (saver_mode != SAVER_OFF && saver_clock_at && idle >= saver_delay_seconds * 1000u) {
        if (!saver_overlay) show_screensaver();
        refresh_screensaver();
    }
}
