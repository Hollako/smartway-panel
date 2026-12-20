#pragma once
#include "smartway_pixels.h"
static const lv_img_dsc_t smartway_logo = {
    .header = { .cf=LV_IMG_CF_TRUE_COLOR, .w=480, .h=480 },
    .data_size=sizeof(smartway_pixels), .data=(const uint8_t *)smartway_pixels
};
static lv_obj_t *splash_status;
static int64_t splash_start;
static bool wait_for_ha, skip_wait;

static void continue_offline(lv_event_t *e)
{
    skip_wait=true;
}

static void splash_tick(lv_timer_t *t)
{
    // Start on the first LVGL tick after display initialization. Use wall time,
    // since LVGL also advances while the vendor UI is warming up.
    int64_t now=esp_timer_get_time();
    if (!splash_start) splash_start=now;
    if (now-splash_start<4000000) return;
    char ip[16];
    bool network=panel_network_ip(ip,sizeof(ip));
    if (wait_for_ha && !skip_wait && !(network && panel_fresh(&layout_stamp))) {
        const char *message="Waiting Server Connection";
        if (strcmp(lv_label_get_text(splash_status),message))
            lv_label_set_text(splash_status,message);
        lv_obj_clear_flag(lv_obj_get_parent(splash_status),LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_del(t->user_data);
    lv_timer_del(t);
    ESP_LOGI("smartway","Startup logo dismissed after %lu ms (%s)",
        (unsigned long)((now-splash_start)/1000),!wait_for_ha ? "setup or OTA" : skip_wait ? "manual" : "HA ready");
}

static void startup_logo(bool configured_panel)
{
    wait_for_ha=configured_panel;
    skip_wait=false;
    splash_start=0;
    lv_obj_t *cover=panel_box();
    lv_obj_t *img=lv_img_create(cover);
    lv_img_set_src(img,&smartway_logo);
    lv_obj_center(img);
    if (wait_for_ha) {
        lv_obj_t *bar=lv_obj_create(cover);
        lv_obj_set_size(bar,480,70);
        lv_obj_align(bar,LV_ALIGN_BOTTOM_MID,0,0);
        lv_obj_set_style_pad_all(bar,0,0);
        lv_obj_set_style_bg_color(bar,lv_color_hex(0x060d20),0);
        lv_obj_set_style_border_width(bar,0,0);
        lv_obj_clear_flag(bar,LV_OBJ_FLAG_SCROLLABLE);
        splash_status=lv_label_create(bar);
        lv_obj_set_style_text_color(splash_status,lv_color_white(),0);
        lv_obj_set_style_text_font(splash_status,&lv_font_montserrat_14,0);
        lv_obj_align(splash_status,LV_ALIGN_LEFT_MID,16,0);
        panel_action(bar,266,9,"Continue offline",continue_offline);
        lv_obj_add_flag(bar,LV_OBJ_FLAG_HIDDEN);
    }
    lv_timer_create(splash_tick,150,cover);
}

#include "portworld_widget_style.h"

enum widget_kind {WIDGET_LIGHT, WIDGET_SWITCH, WIDGET_COVER, WIDGET_CLIMATE, WIDGET_FAN,
                  WIDGET_REMOTE, WIDGET_MEDIA, WIDGET_DIMMER, WIDGET_NONE};
static lv_obj_t *area_title, *connection_label, *nav_buttons[2], *tabs[WIDGET_NONE], *widget_grid, *empty_label;
static enum widget_kind selected_kind = WIDGET_NONE;
enum { SCENE_COUNT = 20, SCENE_ROW_HEIGHT = 66, SCENE_ROW_WIDTH = 464,
       SCENE_BUTTON_WIDTH = 86, SCENE_BUTTON_GAP = 8, SCENE_HOLD_MS = 1000,
       SCENE_PAGE_COLUMNS = 3, SCENE_PAGE_BUTTON_WIDTH = 148, SCENE_PAGE_BUTTON_HEIGHT = 92,
       SCENE_PAGE_GAP = 10 };
enum { DASHBOARD_WIDTH = 480, DASHBOARD_HEADER_HEIGHT = 132, WIDGET_GRID_HEIGHT = 334 };
static lv_obj_t *scene_row;
static unsigned scene_count;
static void home_visibility(lv_obj_t *object, bool visible);
static struct scene_button {
    lv_obj_t *button, *label, *icon, *fallback;
    lv_img_dsc_t mask;
    unsigned char pixels[MDI_ICON_BYTES];
    char token[TOKEN_BYTES];
    char save[TOKEN_BYTES], save_id[TOKEN_BYTES];
    uint32_t pressed_at;
    bool matched;
} *scene_buttons;
#define AC_CHOICES 32
#define AC_GROUPS 6
typedef struct {
    char labels[AC_CHOICES][29];
    const char *map[AC_CHOICES + AC_CHOICES/4 + 1];
    unsigned count;
} ac_choice_map;
static struct {
    lv_obj_t *card, *caption, *state, *badge, *slider;
    lv_obj_t *actions[3], *action_labels[3];
    lv_obj_t *inline_row, *inline_buttons[AC_GROUPS], *inline_titles[AC_GROUPS];
    lv_obj_t *climate_room, *climate_humidity, *climate_target_caption;
    lv_obj_t *climate_dial, *climate_glow[2], *mode_row, *cycle_row, *cycle_buttons[AC_GROUPS];
    lv_obj_t *cycle_icons[AC_GROUPS], *cycle_labels[AC_GROUPS];
    lv_obj_t *cycle_bars[AC_GROUPS][3];
    unsigned cycle_next[AC_GROUPS];
    lv_obj_t *media_volume;
    lv_obj_t *mdi_icon;
    lv_img_dsc_t mdi_image;
    unsigned char mdi_mask[MDI_ICON_BYTES];
    ac_choice_map *choices[AC_GROUPS];
    char tokens[3][TOKEN_BYTES];
    char level_token[TOKEN_BYTES];
    char inline_tokens[AC_GROUPS][TOKEN_BYTES];
    room_tile_t shape;
    bool on, vertical;
    enum widget_kind kind;
} tiles[WIDGET_COUNT];

static void set_text(lv_obj_t *label, const char *text)
{
    if (label && strcmp(lv_label_get_text(label), text)) lv_label_set_text(label, text);
}

static void set_fitted_text(lv_obj_t *label, const char *text, const lv_font_t *preferred,
                            lv_coord_t width, bool bold)
{
    if (!label || width <= 0) return;
    static const lv_font_t *const regular[] = {
        &lv_font_montserrat_28, &lv_font_montserrat_24, &lv_font_montserrat_22,
        &lv_font_montserrat_20, &lv_font_montserrat_18, &lv_font_montserrat_16,
        &lv_font_montserrat_14, &lv_font_montserrat_12, &lv_font_montserrat_10,
    };
    static const lv_font_t *const heavier[] = {
        &widget_bold_24, &widget_bold_22, &widget_bold_16, &widget_bold_14,
        &lv_font_montserrat_12, &lv_font_montserrat_10,
    };
    const lv_font_t *const *fonts = bold ? heavier : regular;
    unsigned count = bold ? sizeof(heavier) / sizeof(*heavier) : sizeof(regular) / sizeof(*regular);
    const lv_font_t *font = preferred;
    const size_t length = strlen(text);
    const lv_coord_t spacing = lv_obj_get_style_text_letter_space(label, LV_PART_MAIN);
    for (unsigned i = 0; i < count && lv_txt_get_width(text, length, font, spacing, LV_TEXT_FLAG_NONE) > width; i++) {
        if (fonts[i]->line_height < font->line_height) font = fonts[i];
    }
    if (lv_obj_get_style_text_font(label, LV_PART_MAIN) != font)
        lv_obj_set_style_text_font(label, font, 0);
    if (lv_label_get_long_mode(label) != LV_LABEL_LONG_DOT)
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    if (lv_obj_get_style_width(label, LV_PART_MAIN) != width) lv_obj_set_width(label, width);
    if (lv_obj_get_style_height(label, LV_PART_MAIN) != font->line_height)
        lv_obj_set_height(label, font->line_height);
    set_text(label, text);
}

static void set_enabled(lv_obj_t *button, bool enabled)
{
    if (!button) return;
    if (enabled) lv_obj_clear_state(button, LV_STATE_DISABLED);
    else lv_obj_add_state(button, LV_STATE_DISABLED);
}

static lv_obj_t *dashboard_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                                 lv_align_t align, int x, int y)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(0xf5f8ff), 0);
    lv_label_set_text(label, text);
    lv_obj_align(label, align, x, y);
    return label;
}

static void style_dashboard_button(lv_obj_t *button)
{
    const hub_palette_t *p = panel_palette();
    lv_obj_set_style_bg_color(button, p->bg_card2, 0);
    lv_obj_set_style_bg_color(button, p->bg_card, LV_STATE_DISABLED);
    lv_obj_set_style_bg_color(button, p->accent2, LV_STATE_CHECKED);
    lv_obj_set_style_shadow_width(button, 0, 0);
}

static lv_obj_t *dashboard_button(lv_obj_t *parent, int width, int height, lv_event_cb_t click,
                                  unsigned index)
{
    lv_obj_t *button = lv_btn_create(parent);
    lv_obj_set_size(button, width, height);
    style_dashboard_button(button);
    if (click) lv_obj_add_event_cb(button, click, LV_EVENT_CLICKED, (void *)(uintptr_t)index);
    return button;
}

static void disable_tile(unsigned slot)
{
    memset(tiles[slot].tokens, 0, sizeof(tiles[slot].tokens));
    tiles[slot].level_token[0] = 0;
    memset(tiles[slot].inline_tokens,0,sizeof(tiles[slot].inline_tokens));
    for (unsigned i=0; i<AC_GROUPS; i++) {
        set_enabled(tiles[slot].inline_buttons[i],false);
        set_enabled(tiles[slot].cycle_buttons[i],false);
    }
    set_enabled(tiles[slot].slider, false);
    for (unsigned i = 0; i < 3; i++) set_enabled(tiles[slot].actions[i], false);
}

static enum widget_kind widget_kind_for(const char *kind)
{
    static const char *const names[WIDGET_NONE] = {
        "light", "switch", "cover", "climate", "fan", "remote", "media_player", "dimmer",
    };
    for (unsigned i=0; i<WIDGET_NONE; i++)
        if (!strcmp(names[i],kind)) return i;
    return WIDGET_NONE;
}

static lv_obj_t *vendor_label(lv_obj_t *row, const char *text, lv_color_t color)
{
    lv_obj_t *label = lv_label_create(row);
    lv_label_set_text(label,text);
    hub_style_label(label,color,widget_body_font());
    return label;
}

static lv_obj_t *vendor_action(lv_obj_t *row, unsigned slot, unsigned index,
                               hub_ico_t icon, const room_tile_metrics_t *tm, bool grow)
{
    const hub_palette_t *p = panel_palette();
    lv_obj_t *button = lv_btn_create(row);
    lv_obj_remove_style_all(button);
    style_ctrl_btn(button,false,false);
    lv_obj_set_style_shadow_width(button,0,0);
    lv_obj_set_size(button,tm->step,tm->ctrl_h);
    if (grow) lv_obj_set_flex_grow(button,1);
    lv_obj_add_event_cb(button,panel_click,LV_EVENT_CLICKED,(void *)(uintptr_t)(slot*3+index));
    if (tiles[slot].kind == WIDGET_REMOTE || tiles[slot].kind == WIDGET_MEDIA) {
        const lv_font_t *font = tiles[slot].kind == WIDGET_MEDIA ? &lv_font_montserrat_22 : &widget_bold_14;
        tiles[slot].action_labels[index] = dashboard_label(button,"",font,
                                                           LV_ALIGN_CENTER,0,0);
    } else {
        lv_obj_t *glyph = hub_ico_add(button,icon,p->t1,tm->ctrl_ico);
        lv_obj_center(glyph);
    }
    tiles[slot].actions[index] = button;
    return button;
}

static hub_ico_t icon_for_widget(enum widget_kind kind, bool vertical)
{
    switch (kind) {
        case WIDGET_SWITCH: return HUB_ICO_PLUG;
        case WIDGET_COVER: return vertical ? HUB_ICO_SHUTTER : HUB_ICO_CURTAIN;
        case WIDGET_CLIMATE: return HUB_ICO_SNOW;
        case WIDGET_FAN: return HUB_ICO_FAN;
        case WIDGET_REMOTE: return HUB_ICO_LINK;
        case WIDGET_MEDIA: return HUB_ICO_ROOM_LIVING;
        default: return HUB_ICO_BULB;
    }
}

static bool is_compact_power_tile(enum widget_kind type)
{
    return type == WIDGET_LIGHT || type == WIDGET_DIMMER ||
           type == WIDGET_SWITCH || type == WIDGET_FAN;
}

static void apply_widget_icon(unsigned slot, const char *encoded)
{
    lv_obj_t *badge = tiles[slot].badge;
    lv_obj_t *fallback = lv_obj_get_child(badge, 0);
    unsigned char mask[MDI_ICON_BYTES];
    size_t size = 0;
    if (strlen(encoded) != 192 ||
        mbedtls_base64_decode(mask, sizeof(mask), &size, (const unsigned char *)encoded, 192) ||
        size != sizeof(mask)) {
        lv_obj_clear_flag(fallback, LV_OBJ_FLAG_HIDDEN);
        if (tiles[slot].mdi_icon) lv_obj_add_flag(tiles[slot].mdi_icon, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (!tiles[slot].mdi_icon) {
        tiles[slot].mdi_icon = lv_img_create(badge);
        tiles[slot].mdi_image = (lv_img_dsc_t){
            .header = {.cf = LV_IMG_CF_ALPHA_2BIT, .w = 24, .h = 24},
            .data_size = sizeof(mask),
            .data = tiles[slot].mdi_mask,
        };
        lv_obj_clear_flag(tiles[slot].mdi_icon, LV_OBJ_FLAG_CLICKABLE);
        lv_img_set_src(tiles[slot].mdi_icon, &tiles[slot].mdi_image);
        lv_obj_center(tiles[slot].mdi_icon);
    }
    lv_obj_t *icon = tiles[slot].mdi_icon;
    if (memcmp(tiles[slot].mdi_mask, mask, sizeof(mask))) {
        memcpy(tiles[slot].mdi_mask, mask, sizeof(mask));
        lv_img_cache_invalidate_src(&tiles[slot].mdi_image);
        lv_obj_invalidate(icon);
    }
    const hub_palette_t *p = panel_palette();
    lv_color_t color = tiles[slot].on ?
        (is_compact_power_tile(tiles[slot].kind) ? p->ink_on : p->accent) : p->t3;
    lv_obj_set_style_img_recolor(icon, color, 0);
    lv_obj_clear_flag(icon, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(fallback, LV_OBJ_FLAG_HIDDEN);
}

static void paint_compact_power_state(unsigned slot, bool on)
{
    const hub_palette_t *p = panel_palette();
    room_tile_metrics_t tm;
    tile_metrics(tiles[slot].shape,&tm);
    lv_obj_t *card = tiles[slot].card;
    lv_obj_t *badge = tiles[slot].badge;
    lv_obj_t *power = tiles[slot].actions[1];
    lv_color_t fill = on ? lv_color_mix(p->accent,p->bg_card,LV_OPA_80) : p->bg_card;
    lv_obj_set_style_bg_color(card,fill,0);
    lv_obj_set_style_border_side(card,LV_BORDER_SIDE_FULL,0);
    lv_obj_set_style_border_width(card,1,0);
    lv_obj_set_style_border_opa(card,on ? LV_OPA_TRANSP : LV_OPA_COVER,0);
    lv_obj_set_style_border_color(card,p->line,0);
    lv_obj_set_style_text_color(tiles[slot].caption,on ? p->ink_on : p->t1,0);
    lv_obj_set_style_text_color(tiles[slot].state,on ? p->ink_on : p->t3,0);
    lv_obj_set_style_bg_color(badge,on ? p->accent : p->bg_card2,0);
    hub_ico_rebind(lv_obj_get_child(badge,0),icon_for_widget(tiles[slot].kind,false),
                   on ? p->ink_on : p->t3,tm.ico);
    if (tiles[slot].mdi_icon)
        lv_obj_set_style_img_recolor(tiles[slot].mdi_icon,on ? p->ink_on : p->t3,0);
    lv_obj_set_style_bg_color(power,on ? p->ink_on : p->bg_card2,0);
    lv_obj_set_style_border_opa(power,on ? LV_OPA_TRANSP : LV_OPA_COVER,0);
    hub_ico_rebind(lv_obj_get_child(power,0),HUB_ICO_POWER,on ? p->accent : p->t2,tm.pwr_ico);
    if (tiles[slot].slider) {
        lv_obj_set_style_bg_color(tiles[slot].slider,on ? p->accent2 : p->bg_elev,LV_PART_MAIN);
        lv_obj_set_style_bg_color(tiles[slot].slider,on ? p->ink_on : p->accent,LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(tiles[slot].slider,on ? p->ink_on : p->bg_card,LV_PART_KNOB);
    }
    tiles[slot].on = on;
}

// The row order follows Portworld's paint_widget(). The buttons use HA
// tokens instead of mutating the vendor hub model.
static void make_level_slider(lv_obj_t *cell, unsigned slot, const room_tile_metrics_t *tm)
{
    lv_obj_t *slider = lv_slider_create(cell);
    tiles[slot].slider = slider;
    lv_obj_set_width(slider,LV_PCT(100));
    lv_obj_set_height(slider,tm->slider_h);
    lv_slider_set_range(slider,0,100);
    style_dimmer_slider(slider,false);
    lv_obj_clear_flag(slider,LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(slider,panel_slider,LV_EVENT_RELEASED,(void *)(uintptr_t)slot);
}

static lv_obj_t *make_climate_arc(lv_obj_t *parent, int width, lv_opa_t track_opacity)
{
    lv_obj_t *arc = lv_arc_create(parent);
    // Increase the diameter with the stroke so all layers share a centerline.
    lv_obj_set_size(arc,124 + width,124 + width);
    lv_obj_center(arc);
    lv_obj_clear_flag(arc,LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_style(arc,NULL,LV_PART_KNOB);
    lv_arc_set_rotation(arc,135);
    lv_arc_set_bg_angles(arc,0,270);
    lv_arc_set_range(arc,0,100);
    lv_obj_set_style_arc_width(arc,8,LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc,width,LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc,true,LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(arc,true,LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc,panel_palette()->bg_card2,LV_PART_MAIN);
    lv_obj_set_style_arc_opa(arc,track_opacity,LV_PART_MAIN);
    return arc;
}

static void set_climate_dial(unsigned slot, int value, lv_color_t accent)
{
    lv_obj_t *layers[] = {tiles[slot].climate_glow[0],tiles[slot].climate_glow[1],tiles[slot].climate_dial};
    const lv_opa_t opacity[] = {LV_OPA_10,LV_OPA_30,LV_OPA_COVER};
    for (unsigned i=0; i<3; i++) {
        lv_obj_set_style_arc_color(layers[i],accent,LV_PART_INDICATOR);
        lv_obj_set_style_arc_opa(layers[i],value < 0 ? LV_OPA_TRANSP : opacity[i],LV_PART_INDICATOR);
        lv_arc_set_value(layers[i],value < 0 ? 0 : value);
    }
}

static void paint_portworld_widget(unsigned slot, enum widget_kind type, room_tile_t shape,
                                  bool on, bool vertical)
{
    const hub_palette_t *p = panel_palette();
    lv_obj_t *cell = tiles[slot].card;
    lv_obj_clean(cell);
    tiles[slot].kind = type;
    tiles[slot].shape = shape;
    tiles[slot].on = on;
    tiles[slot].vertical = vertical;
    tiles[slot].slider = NULL;
    tiles[slot].mdi_icon = NULL;
    tiles[slot].inline_row = NULL;
    for (unsigned i=0; i<AC_GROUPS; i++)
        if (tiles[slot].choices[i]) tiles[slot].choices[i]->count = 0;
    memset(tiles[slot].inline_buttons,0,sizeof(tiles[slot].inline_buttons));
    memset(tiles[slot].cycle_buttons,0,sizeof(tiles[slot].cycle_buttons));
    memset(tiles[slot].actions,0,sizeof(tiles[slot].actions));
    memset(tiles[slot].action_labels,0,sizeof(tiles[slot].action_labels));

    room_tile_metrics_t tm;
    tile_metrics(shape,&tm);
    cell_prep(cell,on && !is_compact_power_tile(type),&tm);
    if (type == WIDGET_MEDIA && on)
        lv_obj_set_style_bg_color(cell,lv_color_mix(p->accent,p->bg_card,LV_OPA_20),0);
    lv_obj_t *top = mk_flex_row(cell);
    lv_obj_set_style_pad_column(top,6,0);
    hub_ico_t icon = icon_for_widget(type,vertical);
    tiles[slot].badge = add_badge(top,icon,on,&tm);
    bool has_header_title = type == WIDGET_COVER || type == WIDGET_CLIMATE ||
                            type == WIDGET_REMOTE || type == WIDGET_MEDIA;
    if (has_header_title && type != WIDGET_MEDIA && type != WIDGET_COVER)
        tiles[slot].caption = mk_title_lbl(top,"",p->t1);

    if (!has_header_title) {
        if (type == WIDGET_DIMMER)
            tiles[slot].state = vendor_label(top,"",p->t3);
        tiles[slot].actions[1] = add_pwr_btn(top,on,slot*3+1,&tm);
    } else if (type == WIDGET_COVER) {
        lv_obj_t *heading = mk_flex_row(top);
        lv_obj_set_width(heading, 0);
        lv_obj_set_flex_grow(heading, 1);
        lv_obj_set_flex_flow(heading, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(heading, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(heading, 2, 0);
        tiles[slot].caption = vendor_label(heading,"",p->t1);
        tiles[slot].state = vendor_label(heading,"",p->t3);
    } else if (type == WIDGET_CLIMATE) {
        lv_obj_set_style_pad_column(top,9,0);
        lv_obj_set_style_border_width(cell,0,0);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_all(cell, 12, 0);
        lv_obj_set_style_pad_row(cell, 6, 0);
        lv_obj_set_style_text_font(tiles[slot].caption,&widget_bold_24,0);
        lv_obj_t *readings = mk_flex_row(cell);
        lv_obj_set_flex_align(readings,LV_FLEX_ALIGN_SPACE_EVENLY,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER);
        tiles[slot].climate_room = vendor_label(readings,"Room --",p->t1);
        tiles[slot].climate_humidity = vendor_label(readings,"Humidity --",p->t1);
    }
    if (is_compact_power_tile(type)) {
        lv_obj_set_style_pad_ver(cell,8,0);
        lv_obj_set_style_pad_row(cell,3,0);
    } else if (type != WIDGET_MEDIA && type != WIDGET_CLIMATE) {
        mk_spacer(cell,tm.use_spacer);
    }
    lv_obj_t *bottom = mk_flex_row(cell);
    lv_obj_set_style_pad_column(bottom,5,0);
    if (is_compact_power_tile(type)) {
        lv_obj_set_flex_flow(bottom,LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(bottom,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(bottom,2,0);
        tiles[slot].caption = vendor_label(bottom,"",p->t1);
        lv_obj_set_width(tiles[slot].caption,LV_PCT(100));
        lv_label_set_long_mode(tiles[slot].caption,LV_LABEL_LONG_WRAP);
    } else if (!has_header_title) {
        tiles[slot].caption = mk_title_lbl(bottom,"",p->t1);
    }

    if (type == WIDGET_COVER || type == WIDGET_REMOTE) {
        if (type == WIDGET_REMOTE) tiles[slot].state = vendor_label(top,"",p->t3);
        const hub_ico_t controls[3] = {
            vertical ? HUB_ICO_UP : HUB_ICO_LEFT, HUB_ICO_STOP,
            vertical ? HUB_ICO_DOWN : HUB_ICO_RIGHT,
        };
        if (type == WIDGET_COVER) {
            tm.ctrl_h = 44;
            tm.ctrl_ico = 22;
        }
        for (unsigned i=0; i<3; i++) vendor_action(bottom,slot,i,controls[i],&tm,true);
        if (type == WIDGET_COVER) make_level_slider(cell,slot,&tm);
    } else if (type == WIDGET_CLIMATE) {
        lv_obj_set_flex_align(bottom,LV_FLEX_ALIGN_SPACE_EVENLY,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER);
        room_tile_metrics_t temperature_controls = tm;
        temperature_controls.step = 62;
        temperature_controls.ctrl_h = 48;
        temperature_controls.ctrl_ico = 26;
        vendor_action(bottom,slot,0,HUB_ICO_MINUS,&temperature_controls,false);
        lv_obj_t *target = lv_obj_create(bottom);
        lv_obj_remove_style_all(target);
        lv_obj_set_size(target,164,148);
        lv_obj_clear_flag(target,LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(target,LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        tiles[slot].climate_glow[0] = make_climate_arc(target,24,LV_OPA_TRANSP);
        tiles[slot].climate_glow[1] = make_climate_arc(target,16,LV_OPA_TRANSP);
        tiles[slot].climate_dial = make_climate_arc(target,8,LV_OPA_COVER);
        tiles[slot].state = dashboard_label(target,"--",&widget_bold_32,LV_ALIGN_CENTER,0,-7);
        lv_obj_set_style_text_align(tiles[slot].state,LV_TEXT_ALIGN_CENTER,0);
        tiles[slot].climate_target_caption = dashboard_label(target,"Setpoint",&widget_bold_14,
                                                            LV_ALIGN_CENTER,0,23);
        vendor_action(bottom,slot,2,HUB_ICO_PLUS,&temperature_controls,false);
        tiles[slot].mode_row = mk_flex_row(cell);
        lv_obj_set_flex_flow(tiles[slot].mode_row,LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(tiles[slot].mode_row,4,0);
        tiles[slot].cycle_row = mk_flex_row(cell);
        lv_obj_set_style_pad_column(tiles[slot].cycle_row,6,0);
        for (unsigned i=0; i<AC_GROUPS; i++) {
            lv_obj_t *button = dashboard_button(tiles[slot].cycle_row,0,42,NULL,0);
            lv_obj_set_flex_grow(button,1);
            lv_obj_add_event_cb(button,panel_climate_cycle,LV_EVENT_CLICKED,(void *)(uintptr_t)(slot*AC_GROUPS+i));
            tiles[slot].cycle_buttons[i] = button;
            tiles[slot].cycle_icons[i] = dashboard_label(button,"",&lv_font_montserrat_14,LV_ALIGN_LEFT_MID,6,0);
            tiles[slot].cycle_labels[i] = dashboard_label(button,"",&widget_bold_14,LV_ALIGN_LEFT_MID,28,0);
            lv_label_set_long_mode(tiles[slot].cycle_labels[i],LV_LABEL_LONG_DOT);
            for (unsigned bar=0; bar<3; bar++) {
                lv_obj_t *segment = lv_obj_create(button);
                lv_obj_remove_style_all(segment);
                lv_obj_clear_flag(segment,LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
                lv_obj_set_size(segment,4,5+4*bar);
                lv_obj_align(segment,LV_ALIGN_LEFT_MID,6+6*bar,4-2*bar);
                lv_obj_set_style_bg_opa(segment,LV_OPA_COVER,0);
                lv_obj_set_style_radius(segment,1,0);
                tiles[slot].cycle_bars[i][bar] = segment;
            }
        }
        tiles[slot].inline_row = mk_flex_row(cell);
        lv_obj_set_flex_flow(tiles[slot].inline_row,LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(tiles[slot].inline_row,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(tiles[slot].inline_row,4,0);
        for (unsigned i=0; i<AC_GROUPS; i++) {
            lv_obj_t *row = i == 0 ? tiles[slot].mode_row : tiles[slot].inline_row;
            tiles[slot].inline_titles[i] = vendor_label(row,"",p->t2);
            lv_obj_t *matrix = lv_btnmatrix_create(row);
            tiles[slot].inline_buttons[i] = matrix;
            lv_obj_set_width(matrix,LV_PCT(100));
            lv_obj_set_style_bg_opa(matrix,LV_OPA_TRANSP,LV_PART_MAIN);
            lv_obj_set_style_border_width(matrix,0,LV_PART_MAIN);
            lv_obj_set_style_pad_all(matrix,0,LV_PART_MAIN);
            lv_obj_set_style_pad_gap(matrix,4,LV_PART_MAIN);
            lv_obj_set_style_bg_color(matrix,p->bg_card2,LV_PART_ITEMS);
            lv_obj_set_style_bg_color(matrix,p->accent,LV_PART_ITEMS|LV_STATE_CHECKED);
            lv_obj_set_style_text_color(matrix,p->t1,LV_PART_ITEMS);
            lv_obj_set_style_text_color(matrix,p->ink_on,LV_PART_ITEMS|LV_STATE_CHECKED);
            lv_obj_set_style_text_font(matrix,&widget_bold_14,LV_PART_ITEMS);
            lv_obj_add_event_cb(matrix,panel_inline,LV_EVENT_VALUE_CHANGED,(void *)(uintptr_t)(slot*AC_GROUPS+i));
        }
    } else if (type == WIDGET_MEDIA) {
        lv_obj_t *transport = mk_flex_row(top);
        lv_obj_set_width(transport,LV_SIZE_CONTENT);
        lv_obj_set_style_pad_column(transport,6,0);
        for (unsigned i=0; i<3; i++) vendor_action(transport,slot,i,HUB_ICO_STOP,&tm,false);
        lv_obj_set_flex_flow(bottom,LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(bottom,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(bottom,2,0);
        tiles[slot].caption = vendor_label(bottom,"",p->t1);
        lv_obj_set_style_text_font(tiles[slot].caption,&widget_bold_22,0);
        lv_obj_set_width(tiles[slot].caption,LV_PCT(100));
        lv_label_set_long_mode(tiles[slot].caption,LV_LABEL_LONG_DOT);
        tiles[slot].state = vendor_label(bottom,"",p->t2);
        lv_obj_set_width(tiles[slot].state,LV_PCT(100));
        lv_label_set_long_mode(tiles[slot].state,LV_LABEL_LONG_DOT);
        lv_obj_t *volume = mk_flex_row(cell);
        lv_obj_set_style_pad_column(volume,10,0);
        tiles[slot].media_volume = vendor_label(volume,"",p->t2);
        lv_obj_set_style_text_font(tiles[slot].media_volume,&widget_bold_14,0);
        make_level_slider(volume,slot,&tm);
        lv_obj_set_width(tiles[slot].slider,0);
        lv_obj_set_flex_grow(tiles[slot].slider,1);
    } else if (type == WIDGET_FAN) {
        lv_obj_t *speed = mk_flex_row(bottom);
        lv_obj_set_style_pad_column(speed,4,0);
        tm.step = 26;
        tm.ctrl_h = lv_font_get_line_height(hub_font());
        lv_obj_set_height(speed,tm.ctrl_h);
        tm.ctrl_ico = 14;
        vendor_action(speed,slot,0,HUB_ICO_MINUS,&tm,false);
        tiles[slot].state = vendor_label(speed,"",p->t3);
        vendor_action(speed,slot,2,HUB_ICO_PLUS,&tm,false);
    } else if (type == WIDGET_DIMMER) {
        lv_obj_t *slider_row = mk_flex_row(bottom);
        lv_obj_set_height(slider_row,lv_font_get_line_height(hub_font()));
        lv_obj_set_flex_align(slider_row,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER);
        tm.slider_h = 6;
        make_level_slider(slider_row,slot,&tm);
        lv_obj_set_width(tiles[slot].slider,LV_PCT(90));
        lv_obj_set_ext_click_area(tiles[slot].slider,8);
    } else {
        tiles[slot].state = vendor_label(bottom,"",p->t3);
    }

    if (type == WIDGET_LIGHT || type == WIDGET_SWITCH || type == WIDGET_FAN)
        lv_obj_add_flag(cell,LV_OBJ_FLAG_CLICKABLE);
    else lv_obj_clear_flag(cell,LV_OBJ_FLAG_CLICKABLE);
    if (is_compact_power_tile(type)) paint_compact_power_state(slot,on);
}

static lv_color_t climate_color(const char *mode)
{
    if (!strcmp(mode,"cool")) return lv_color_hex(0x45a8ff);
    if (!strcmp(mode,"heat")) return lv_color_hex(0xff8648);
    if (!strcmp(mode,"dry")) return lv_color_hex(0xf4b747);
    if (!strcmp(mode,"fan_only")) return lv_color_hex(0x35d4c3);
    if (!strcmp(mode,"auto") || !strcmp(mode,"heat_cool")) return lv_color_hex(0xb89aff);
    return panel_palette()->t3;
}

static void show_climate_cycle(unsigned slot, unsigned group, const char *field,
                               const char *value, const char *current, int active, unsigned count,
                               lv_color_t accent)
{
    const bool fan = !strcmp(field,"fan_mode");
    const bool horizontal = !strcmp(field,"swing_horizontal_mode");
    const bool off = value && !strcasecmp(value,"off");
    const bool automatic = value && !strcasecmp(value,"auto");
    unsigned bars = 0;
    const char *symbol = LV_SYMBOL_LOOP;
    if (off) symbol = LV_SYMBOL_MINUS;
    else if (fan && !automatic && active >= 0 && count) {
        bars = ((unsigned)active + 1) * 3 / count;
        if (!bars) bars = 1;
        if (value && !strcasecmp(value,"low")) bars = 1;
        else if (value && !strcasecmp(value,"medium")) bars = 2;
        else if (value && !strcasecmp(value,"high")) bars = 3;
    } else if (!fan && horizontal) {
        if (value && !strcasecmp(value,"left")) symbol = LV_SYMBOL_LEFT;
        else if (value && !strcasecmp(value,"right")) symbol = LV_SYMBOL_RIGHT;
        else symbol = LV_SYMBOL_SHUFFLE;
    } else if (!fan && value) {
        if (!strcasecmp(value,"up")) symbol = LV_SYMBOL_UP;
        else if (!strcasecmp(value,"down")) symbol = LV_SYMBOL_DOWN;
        else if (strcasecmp(value,"on") && strcasecmp(value,"auto") && strcasecmp(value,"both"))
            symbol = LV_SYMBOL_PAUSE;
    }
    lv_obj_t *button = tiles[slot].cycle_buttons[group];
    lv_obj_t *icon = tiles[slot].cycle_icons[group];
    lv_obj_t *label = tiles[slot].cycle_labels[group];
    char caption[58];
    snprintf(caption,sizeof(caption),"%s %s",fan ? "Fan" : horizontal ? "H swing" : "Swing",
             current && *current ? current : "--");
    set_text(label,caption);
    set_text(icon,symbol);
    lv_obj_set_style_text_color(icon,accent,0);
    home_visibility(icon,!bars);
    for (unsigned bar=0; bar<3; bar++) {
        lv_obj_t *segment = tiles[slot].cycle_bars[group][bar];
        lv_obj_set_style_bg_color(segment,bar < bars ? accent : panel_palette()->line,0);
        home_visibility(segment,bars > 0);
    }
    tiles[slot].cycle_next[group] = count ? (active >= 0 && (unsigned)(active + 1) < count ? active + 1 : 0)
                                         : AC_CHOICES;
    set_enabled(button,count && tiles[slot].inline_tokens[group][0]);
    home_visibility(button,count || (current && *current));
}

static int show_climate_choices(unsigned slot, const cJSON *groups, lv_color_t accent)
{
    int height = 0;
    unsigned cycles = 0;
    for (unsigned group=0; group<AC_GROUPS; group++) {
        const cJSON *data = cJSON_GetArrayItem(groups,group);
        const cJSON *labels = cJSON_GetObjectItemCaseSensitive(data,"labels");
        const cJSON *selected = cJSON_GetObjectItemCaseSensitive(data,"active");
        lv_obj_t *matrix = tiles[slot].inline_buttons[group];
        lv_obj_t *title = tiles[slot].inline_titles[group];
        const char *current = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data,"current"));
        const char *cycle = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data,"cycle"));
        const cJSON *cycle_count = cJSON_GetObjectItemCaseSensitive(data,"count");
        bool hidden_active = current && *current && (!cJSON_IsNumber(selected) || selected->valueint < 0);
        char caption[68];
        const char *heading = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data,"title"));
        snprintf(caption,sizeof(caption),"%s%s%s",heading ? heading : "",
                 hidden_active ? "  |  " : "",hidden_active ? current : "");
        set_text(title,caption);
        unsigned count = cycle && cJSON_IsNumber(cycle_count) ? cycle_count->valueint : cJSON_GetArraySize(labels);
        if (count > AC_CHOICES) count = AC_CHOICES;
        home_visibility(tiles[slot].cycle_buttons[group],false);
        if (cycle && (count || (current && *current))) {
            const char *value = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data,"value"));
            int active = cJSON_IsNumber(selected) ? selected->valueint : -1;
            show_climate_cycle(slot,group,cycle,value,current,active,count,accent);
            lv_obj_add_flag(matrix,LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(title,LV_OBJ_FLAG_HIDDEN);
            cycles++;
            continue;
        }
        ac_choice_map *memory = tiles[slot].choices[group];
        if (count && !memory) {
            memory = heap_caps_calloc(1,sizeof(*memory),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
            tiles[slot].choices[group] = memory;
        }
        if (!count || !memory) {
            lv_obj_add_flag(matrix,LV_OBJ_FLAG_HIDDEN);
            if (current && *current) {
                lv_obj_clear_flag(title,LV_OBJ_FLAG_HIDDEN);
                height += 26;
            } else lv_obj_add_flag(title,LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        bool changed = memory->count != count;
        unsigned cursor = 0;
        for (unsigned i=0; i<count; i++) {
            const char *label = cJSON_GetStringValue(cJSON_GetArrayItem(labels,i));
            if (!label || !label[0] || !strcmp(label,"\n")) label = "?";
            if (strcmp(memory->labels[i],label)) {
                snprintf(memory->labels[i],sizeof(memory->labels[i]),"%s",label);
                changed = true;
            }
            if (i && i%4==0) memory->map[cursor++] = "\n";
            memory->map[cursor++] = memory->labels[i];
        }
        memory->map[cursor] = "";
        if (changed) {
            lv_btnmatrix_set_map(matrix,memory->map);
            lv_btnmatrix_set_btn_ctrl_all(matrix,LV_BTNMATRIX_CTRL_CLICK_TRIG|LV_BTNMATRIX_CTRL_NO_REPEAT);
            memory->count = count;
        }
        for (unsigned i=0; i<count; i++) {
            bool active = cJSON_IsNumber(selected) && selected->valueint == (int)i;
            bool checked = lv_btnmatrix_has_btn_ctrl(matrix,i,LV_BTNMATRIX_CTRL_CHECKED);
            if (active && !checked) lv_btnmatrix_set_btn_ctrl(matrix,i,LV_BTNMATRIX_CTRL_CHECKED);
            if (!active && checked) lv_btnmatrix_clear_btn_ctrl(matrix,i,LV_BTNMATRIX_CTRL_CHECKED);
        }
        lv_obj_clear_flag(matrix,LV_OBJ_FLAG_HIDDEN);
        bool show_title = !heading || strcmp(heading,"Mode") || hidden_active;
        home_visibility(title,show_title);
        lv_obj_set_style_bg_color(matrix,accent,LV_PART_ITEMS|LV_STATE_CHECKED);
        unsigned rows = (count+3)/4;
        lv_obj_set_height(matrix,rows*43);
        set_enabled(matrix,tiles[slot].inline_tokens[group][0]);
        height += rows*43 + (show_title ? 26 : 4);
    }
    home_visibility(tiles[slot].cycle_row,cycles > 0);
    if (cycles) {
        const int width = (406 - (int)(cycles - 1) * 6) / (int)cycles;
        for (unsigned group=0; group<AC_GROUPS; group++)
            lv_obj_set_width(tiles[slot].cycle_labels[group],width-34);
    }
    home_visibility(tiles[slot].mode_row,
                    !lv_obj_has_flag(tiles[slot].inline_buttons[0],LV_OBJ_FLAG_HIDDEN) ||
                    !lv_obj_has_flag(tiles[slot].inline_titles[0],LV_OBJ_FLAG_HIDDEN));
    bool show_inline = false;
    for (unsigned group=1; group<AC_GROUPS; group++)
        show_inline |= !lv_obj_has_flag(tiles[slot].inline_buttons[group],LV_OBJ_FLAG_HIDDEN) ||
                       !lv_obj_has_flag(tiles[slot].inline_titles[group],LV_OBJ_FLAG_HIDDEN);
    home_visibility(tiles[slot].inline_row,show_inline);
    return height + (cycles ? 48 : 0);
}

static void show_widget(unsigned slot, enum widget_kind type, const char *name, const char *state,
                        const char *const remote_labels[3], unsigned count, unsigned index,
                        bool on, bool vertical, int level, const cJSON *choices,
                        const char *room, const char *humidity, const char *setpoint, bool last_setpoint,
                        const char *climate_mode, int dial_value, bool theme_changed)
{
    if (type == WIDGET_NONE) {
        tiles[slot].kind = type;
        return;
    }
    bool compact = is_compact_power_tile(type) || type == WIDGET_COVER;
    room_tile_t shape = type == WIDGET_MEDIA || type == WIDGET_CLIMATE ? ROOM_TILE_WIDE :
                        compact ? ROOM_TILE_HALF : tile_for_slot(count > 6 ? 6 : count,index);
    if (theme_changed || tiles[slot].kind != type || tiles[slot].shape != shape || tiles[slot].vertical != vertical)
        paint_portworld_widget(slot,type,shape,on,vertical);
    const hub_palette_t *p = panel_palette();
    room_tile_metrics_t tm;
    tile_metrics(shape,&tm);
    if (tiles[slot].on != on && is_compact_power_tile(type)) {
        paint_compact_power_state(slot,on);
    } else if (tiles[slot].on != on) {
        tiles[slot].on = on;
        lv_obj_set_style_border_color(tiles[slot].card,on ? p->accent : p->line,0);
        if (type == WIDGET_MEDIA)
            lv_obj_set_style_bg_color(tiles[slot].card,
                on ? lv_color_mix(p->accent,p->bg_card,LV_OPA_20) : p->bg_card,0);
        lv_obj_t *badge = tiles[slot].badge;
        lv_obj_set_style_bg_color(badge,on ? lv_color_mix(p->accent,p->bg_card,LV_OPA_20) : p->bg_card2,0);
        hub_ico_rebind(lv_obj_get_child(badge,0),icon_for_widget(type,vertical),on ? p->accent : p->t3,tm.ico);
        if (tiles[slot].actions[1] && type != WIDGET_COVER && type != WIDGET_REMOTE && type != WIDGET_MEDIA) {
            lv_obj_t *power = tiles[slot].actions[1];
            lv_obj_set_style_bg_color(power,on ? p->accent : p->bg_card2,0);
            lv_obj_set_style_border_opa(power,on ? LV_OPA_TRANSP : LV_OPA_COVER,0);
            hub_ico_rebind(lv_obj_get_child(power,0),HUB_ICO_POWER,on ? p->ink_on : p->t2,tm.pwr_ico);
        }
    }
    int width = shape == ROOM_TILE_HALF ? 209 : 430;
    if (type == WIDGET_CLIMATE) width = 430;
    int height = shape == ROOM_TILE_SINGLE ? 334 :
                 shape == ROOM_TILE_TALL && count == 2 ? 161 : 141;
    if (is_compact_power_tile(type)) {
        if (type != WIDGET_DIMMER)
            width = 134;  // Three cards plus two 12 px gaps in the 430 px grid.
        height = 104;
    } else if (type == WIDGET_COVER) {
        height = 154;
    } else if (type == WIDGET_MEDIA) {
        height = tiles[slot].level_token[0] ? 148 : 120;
    }
    if (type == WIDGET_CLIMATE) {
        int required = 262 + show_climate_choices(slot,choices,climate_color(climate_mode));
        if (height < required) height = required;
    }
    lv_obj_set_size(tiles[slot].card, width, height);
    lv_coord_t caption_width = width - 2 * tm.pad;
    const lv_font_t *caption_font = widget_body_font();
    if (type == WIDGET_MEDIA) caption_font = &widget_bold_22;
    if (type == WIDGET_CLIMATE) caption_font = &widget_bold_24;
    if (type == WIDGET_COVER) caption_font = &widget_bold_22;
    if (type == WIDGET_COVER || type == WIDGET_REMOTE || type == WIDGET_CLIMATE) {
        caption_width -= tm.badge + 12;
        if (type == WIDGET_REMOTE) caption_width -= 65;
    }
    set_fitted_text(tiles[slot].caption,name,caption_font,caption_width,true);
    if (type == WIDGET_CLIMATE) {
        const lv_color_t accent = climate_color(climate_mode);
        char temperature[32], moisture[32];
        snprintf(temperature,sizeof(temperature),"Room %s",*room ? room : "--");
        snprintf(moisture,sizeof(moisture),"Humidity %s",*humidity ? humidity : "--");
        size_t length = strlen(moisture);
        if (length > 1 && moisture[length-1] == 'H' && moisture[length-2] == '%') moisture[length-1] = 0;
        set_text(tiles[slot].climate_room,temperature);
        set_text(tiles[slot].climate_humidity,moisture);
        set_fitted_text(tiles[slot].state,*setpoint ? setpoint : "--",&widget_bold_32,122,true);
        set_text(tiles[slot].climate_target_caption,last_setpoint ? "Last setpoint" : "Setpoint");
        lv_obj_set_style_bg_color(tiles[slot].card,lv_color_mix(accent,p->bg_card,on ? LV_OPA_10 : LV_OPA_TRANSP),0);
        lv_obj_set_style_text_color(tiles[slot].state,accent,0);
        set_climate_dial(slot,dial_value,accent);
    } else if (type == WIDGET_DIMMER && tiles[slot].level_token[0]) {
        char percent[8];
        snprintf(percent,sizeof(percent),"%u%%",(unsigned)level);
        set_text(tiles[slot].state,percent);
    } else {
        const char *value = type == WIDGET_COVER || type == WIDGET_FAN ? strstr(state," · ") : NULL;
        const char *status = value ? value + 4 : state;
        if (type == WIDGET_COVER)
            set_fitted_text(tiles[slot].state, status, &widget_bold_14, caption_width, true);
        else if (type == WIDGET_MEDIA)
            set_fitted_text(tiles[slot].state, status, widget_body_font(), width - 2 * tm.pad, true);
        else set_text(tiles[slot].state, status);
    }
    if (type == WIDGET_MEDIA) {
        lv_obj_t *volume = tiles[slot].media_volume;
        if (tiles[slot].level_token[0]) {
            char text[24];
            snprintf(text,sizeof(text),"Volume %d%%",level);
            set_text(volume,text);
            lv_obj_clear_flag(volume,LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(volume,LV_OBJ_FLAG_HIDDEN);
        }
    }
    for (unsigned i=0; i<3; i++) {
        lv_obj_t *button = tiles[slot].actions[i];
        if (!button) continue;
        if (type == WIDGET_REMOTE || type == WIDGET_MEDIA) {
            const char *label = remote_labels[i];
            if (type == WIDGET_MEDIA && *label) {
                if (i == 0) label = LV_SYMBOL_PREV;
                else if (i == 2) label = LV_SYMBOL_NEXT;
                else if (!strcmp(label,"Pause")) label = LV_SYMBOL_PAUSE;
                else if (!strcmp(label,"Turn on")) label = LV_SYMBOL_POWER;
                else label = LV_SYMBOL_PLAY;
            }
            if (type == WIDGET_REMOTE)
                set_fitted_text(tiles[slot].action_labels[i], label, &widget_bold_14,
                                (width - 2 * tm.pad - 12) / 3, true);
            else set_text(tiles[slot].action_labels[i],label);
            if (remote_labels[i][0]) lv_obj_clear_flag(button,LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(button,LV_OBJ_FLAG_HIDDEN);
        } else if (type == WIDGET_FAN && i != 1) {
            if (tiles[slot].tokens[i][0]) lv_obj_clear_flag(button,LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(button,LV_OBJ_FLAG_HIDDEN);
        }
        set_enabled(button,tiles[slot].tokens[i][0]);
    }
    if (tiles[slot].slider) {
        if (type == WIDGET_COVER || type == WIDGET_MEDIA) {
            if (tiles[slot].level_token[0]) lv_obj_clear_flag(tiles[slot].slider,LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(tiles[slot].slider,LV_OBJ_FLAG_HIDDEN);
        }
        if (!lv_slider_is_dragged(tiles[slot].slider))
            lv_slider_set_value(tiles[slot].slider,level,LV_ANIM_OFF);
        set_enabled(tiles[slot].slider,tiles[slot].level_token[0]);
    }

}

static enum widget_kind widget_tab(enum widget_kind kind)
{
    if (kind == WIDGET_DIMMER) return WIDGET_LIGHT;
    if (kind == WIDGET_FAN) return WIDGET_SWITCH;
    return kind;
}

static void update_tabs(bool reset)
{
    bool present[WIDGET_NONE] = {false};
    present[WIDGET_LIGHT] = scene_count > 0;
    for (unsigned slot = 0; slot < WIDGET_COUNT; slot++)
        if (tiles[slot].kind != WIDGET_NONE) present[widget_tab(tiles[slot].kind)] = true;

    if (reset || selected_kind == WIDGET_NONE || !present[selected_kind]) {
        selected_kind = WIDGET_NONE;
        for (unsigned kind = 0; kind < WIDGET_NONE; kind++) {
            if (present[kind]) {
                selected_kind = kind;
                break;
            }
        }
    }
    for (unsigned kind = 0; kind < WIDGET_DIMMER; kind++) {
        if (!tabs[kind]) continue;
        if (present[kind]) lv_obj_clear_flag(tabs[kind], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(tabs[kind], LV_OBJ_FLAG_HIDDEN);
        if (kind == selected_kind) lv_obj_add_state(tabs[kind], LV_STATE_CHECKED);
        else lv_obj_clear_state(tabs[kind], LV_STATE_CHECKED);
    }
    for (unsigned slot = 0; slot < WIDGET_COUNT; slot++) {
        if (selected_kind != WIDGET_NONE && widget_tab(tiles[slot].kind) == selected_kind)
            lv_obj_clear_flag(tiles[slot].card, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(tiles[slot].card, LV_OBJ_FLAG_HIDDEN);
    }
    if (scene_row) {
        bool show = selected_kind == WIDGET_LIGHT && scene_count;
        bool shown = !lv_obj_has_flag(scene_row, LV_OBJ_FLAG_HIDDEN);
        if (show != shown) {
            if (show) lv_obj_clear_flag(scene_row, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(scene_row, LV_OBJ_FLAG_HIDDEN);
            lv_obj_align(widget_grid, LV_ALIGN_TOP_MID, 0,
                         DASHBOARD_HEADER_HEIGHT + (show ? SCENE_ROW_HEIGHT : 0));
            lv_obj_set_height(widget_grid, WIDGET_GRID_HEIGHT - (show ? SCENE_ROW_HEIGHT : 0));
        }
    }
    if (selected_kind == WIDGET_NONE) lv_obj_clear_flag(empty_label, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(empty_label, LV_OBJ_FLAG_HIDDEN);
    if (reset) lv_obj_scroll_to_y(widget_grid, 0, LV_ANIM_OFF);
}

static void select_tab(lv_event_t *event)
{
    enum widget_kind kind = (uintptr_t)lv_event_get_user_data(event);
    if (kind == selected_kind) return;
    selected_kind = kind;
    display_click();
    update_tabs(false);
    lv_obj_scroll_to_y(widget_grid, 0, LV_ANIM_OFF);
}

static void make_widget_tile(lv_obj_t *grid, unsigned slot)
{
    lv_obj_t *card = lv_obj_create(grid);
    tiles[slot].card = card;
    tiles[slot].kind = WIDGET_NONE;
    lv_obj_remove_style_all(card);
    lv_obj_add_flag(card,LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(card,panel_click,LV_EVENT_CLICKED,(void *)(uintptr_t)(slot*3+1));
}

enum { ROOM_PHOTO_ID_LENGTH = 24, ROOM_PHOTO_BYTES = DASHBOARD_WIDTH * DASHBOARD_HEADER_HEIGHT * 2 };
static char wanted_photo[ROOM_PHOTO_ID_LENGTH + 1], shown_photo[ROOM_PHOTO_ID_LENGTH + 1];
static lv_obj_t *dashboard_header;
static lv_color_t *header_pixels;

static void paint_dashboard_background(void)
{
    static lv_img_dsc_t image = {
        .header = {.cf = LV_IMG_CF_TRUE_COLOR, .w = DASHBOARD_WIDTH, .h = DASHBOARD_HEADER_HEIGHT},
        .data_size = DASHBOARD_WIDTH * DASHBOARD_HEADER_HEIGHT * sizeof(lv_color_t),
    };
    const lv_color_t base = panel_palette()->bg_deep;
    lv_obj_set_style_bg_color(panel_root, base, 0);
    if (*shown_photo) return;
    if (!header_pixels) {
        header_pixels = heap_caps_malloc(image.data_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!header_pixels) return;
        image.data = (const uint8_t *)header_pixels;
    }
    const lv_color_t glow = lv_color_hex(panel_themes[panel_theme_index].glow);
    const float center_x = panel_themes[panel_theme_index].glow_center_x;
    static const uint8_t dither[4][4] = {
        {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5},
    };
    for (unsigned y = 0; y < DASHBOARD_HEADER_HEIGHT; y++) {
        float dy = (float)y / (DASHBOARD_HEADER_HEIGHT - 1);
        for (unsigned x = 0; x < DASHBOARD_WIDTH; x++) {
            float dx = ((float)x - center_x) / 310.0f;
            float falloff = fmaxf(0.0f, 1.0f - dx * dx - dy * dy);
            float weight = falloff * falloff;
            // Ordered dithering smooths the fade at the display's RGB565 depth.
            float threshold = (dither[y % 4][x % 4] + 0.5f) / 16.0f;
            lv_color_t pixel = base;
            LV_COLOR_SET_R(pixel, (unsigned)(LV_COLOR_GET_R(base) + (LV_COLOR_GET_R(glow) - LV_COLOR_GET_R(base)) * weight + threshold));
            LV_COLOR_SET_G(pixel, (unsigned)(LV_COLOR_GET_G(base) + (LV_COLOR_GET_G(glow) - LV_COLOR_GET_G(base)) * weight + threshold));
            LV_COLOR_SET_B(pixel, (unsigned)(LV_COLOR_GET_B(base) + (LV_COLOR_GET_B(glow) - LV_COLOR_GET_B(base)) * weight + threshold));
            header_pixels[y * DASHBOARD_WIDTH + x] = pixel;
        }
    }
    if (!dashboard_header) {
        dashboard_header = lv_img_create(panel_root);
        lv_obj_clear_flag(dashboard_header, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_img_set_src(dashboard_header, &image);
        lv_obj_align(dashboard_header, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_move_to_index(dashboard_header, 0);
    }
    lv_obj_invalidate(dashboard_header);
}

static void show_dashboard_photo(const unsigned char *pixels)
{
    if (!dashboard_header || !header_pixels) return;
    memcpy(header_pixels, pixels, ROOM_PHOTO_BYTES);
    memcpy(shown_photo, wanted_photo, sizeof(shown_photo));
    lv_obj_invalidate(dashboard_header);
}

static void expect_dashboard_photo(const char *id, const unsigned char *cached)
{
    if (strlen(id) != ROOM_PHOTO_ID_LENGTH ||
        strspn(id, "0123456789abcdef") != ROOM_PHOTO_ID_LENGTH) id = "";
    if (!strcmp(wanted_photo, id)) return;
    snprintf(wanted_photo, sizeof(wanted_photo), "%s", id);
    if (cached && dashboard_header && header_pixels) {
        show_dashboard_photo(cached);
        return;
    }
    if (*shown_photo) {
        shown_photo[0] = '\0';
        paint_dashboard_background();
    }
}

enum { HOME_AREA_COUNT = 8, HOME_SCENES_NAV = 3 + HOME_AREA_COUNT,
       HOME_PHOTO_WIDTH = 120, HOME_PHOTO_HEIGHT = 66, HOME_TILE_HEIGHT = 112,
       HOME_TILE_WIDE = 210, HOME_TILE_NARROW = 136 };
enum { HOME_ICON_SIZE = 48, HOME_ICON_BYTES = 4 * MDI_ICON_BYTES };
static lv_obj_t *home_button, *home_grid, *tab_row;
enum { HOME_NAV_SIZE = 46, HEADER_NAV_RIGHT = -24, HEADER_NAV_TOP = 4 };
static lv_obj_t *home_scenes_button, *home_scenes_icon, *home_scenes_fallback;
static unsigned char home_scenes_pixels[MDI_ICON_BYTES];
static lv_img_dsc_t home_scenes_mask = {
    .header = {.cf = LV_IMG_CF_ALPHA_2BIT, .w = 24, .h = 24},
    .data_size = MDI_ICON_BYTES, .data = home_scenes_pixels,
};
static lv_obj_t *home_header_image;
static char wanted_home_photo[ROOM_PHOTO_ID_LENGTH + 1], shown_home_photo[ROOM_PHOTO_ID_LENGTH + 1];
static lv_color_t *home_header_pixels;
static lv_obj_t *area_icon;
static unsigned char *area_icon_pixels;
static lv_img_dsc_t area_icon_mask = {
    .header = {.cf = LV_IMG_CF_ALPHA_2BIT, .w = HOME_ICON_SIZE, .h = HOME_ICON_SIZE},
    .data_size = HOME_ICON_BYTES,
};
static bool home_visible;
static struct {
    lv_obj_t *button, *title, *image, *icon, *fallback;
    lv_img_dsc_t photo, mask;
    unsigned char *icon_pixels;
    unsigned width;
    bool has_photo, has_icon;
} home_tiles[HOME_AREA_COUNT];

static void home_visibility(lv_obj_t *object, bool visible)
{
    if (visible) lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}

static void home_photo_press_feedback(lv_event_t *event)
{
    lv_obj_t *image = lv_event_get_user_data(event);
    if (lv_event_get_code(event) == LV_EVENT_PRESSED)
        lv_obj_add_state(image, LV_STATE_PRESSED);
    else
        lv_obj_clear_state(image, LV_STATE_PRESSED);
}

static void update_home_header(void)
{
    bool show = home_visible && home_header_image && *wanted_home_photo &&
                !strcmp(wanted_home_photo, shown_home_photo);
    if (home_header_image) home_visibility(home_header_image, show);
    int top = show ? DASHBOARD_HEADER_HEIGHT : 68;
    lv_obj_align(home_grid, LV_ALIGN_TOP_MID, 0, top);
    lv_obj_set_height(home_grid, 467 - top);
}

static void expect_home_header(const char *id)
{
    if (strlen(id) != ROOM_PHOTO_ID_LENGTH ||
        strspn(id, "0123456789abcdef") != ROOM_PHOTO_ID_LENGTH) id = "";
    if (strcmp(wanted_home_photo, id)) {
        snprintf(wanted_home_photo, sizeof(wanted_home_photo), "%s", id);
    }
    update_home_header();
}

static void show_home_header(const unsigned char *pixels)
{
    static lv_img_dsc_t image = {
        .header = {.cf = LV_IMG_CF_TRUE_COLOR, .w = DASHBOARD_WIDTH, .h = DASHBOARD_HEADER_HEIGHT},
        .data_size = ROOM_PHOTO_BYTES,
    };
    if (!home_header_pixels) {
        home_header_pixels = heap_caps_malloc(ROOM_PHOTO_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!home_header_pixels) return;
        image.data = (const uint8_t *)home_header_pixels;
        home_header_image = lv_img_create(panel_root);
        lv_obj_clear_flag(home_header_image, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_img_set_src(home_header_image, &image);
        lv_obj_align(home_header_image, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_move_to_index(home_header_image, 0);
    }
    memcpy(home_header_pixels, pixels, ROOM_PHOTO_BYTES);
    memcpy(shown_home_photo, wanted_home_photo, sizeof(shown_home_photo));
    lv_obj_invalidate(home_header_image);
    update_home_header();
}

static void style_scene_button(struct scene_button *scene)
{
    const hub_palette_t *palette = panel_palette();
    lv_obj_t *button = scene->button;
    style_dashboard_button(button);
    lv_obj_set_style_bg_color(button, palette->accent2, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(button, palette->accent, LV_STATE_USER_1);
}

static void set_scene_highlight(struct scene_button *scene, bool matched, bool theme_changed)
{
    if (matched) lv_obj_add_state(scene->button, LV_STATE_USER_1);
    else lv_obj_clear_state(scene->button, LV_STATE_USER_1);
    if (theme_changed || scene->matched != matched) {
        const lv_color_t ink = matched ? panel_palette()->ink_on : lv_color_white();
        lv_obj_set_style_text_color(scene->label, ink, 0);
        lv_obj_set_style_text_color(scene->fallback, ink, 0);
        lv_obj_set_style_img_recolor(scene->icon, ink, 0);
        scene->matched = matched;
    }
}

static void create_scene_button(unsigned index)
{
    if (!scene_row) {
        scene_row = lv_obj_create(panel_root);
        lv_obj_remove_style_all(scene_row);
        lv_obj_add_flag(scene_row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(scene_row, LV_DIR_HOR);
        lv_obj_set_scrollbar_mode(scene_row, LV_SCROLLBAR_MODE_AUTO);
        lv_obj_set_size(scene_row, SCENE_ROW_WIDTH, SCENE_ROW_HEIGHT);
        lv_obj_align(scene_row, LV_ALIGN_TOP_MID, 0, DASHBOARD_HEADER_HEIGHT);
        home_visibility(scene_row, false);
    }
    lv_obj_t *button = dashboard_button(scene_row, SCENE_BUTTON_WIDTH, 58, NULL, index);
    lv_obj_add_event_cb(button, panel_scene, LV_EVENT_PRESSED, (void *)(uintptr_t)index);
    lv_obj_add_event_cb(button, panel_scene, LV_EVENT_PRESSING, (void *)(uintptr_t)index);
    lv_obj_add_event_cb(button, panel_scene, LV_EVENT_CLICKED, (void *)(uintptr_t)index);
    scene_buttons[index].button = button;
    lv_obj_align(button, LV_ALIGN_TOP_LEFT, 0, 4);
    lv_obj_set_style_pad_all(button, 0, 0);
    scene_buttons[index].fallback = dashboard_label(button, LV_SYMBOL_LIST, &lv_font_montserrat_18,
                                                     LV_ALIGN_TOP_MID, 0, 9);
    lv_obj_set_style_text_color(scene_buttons[index].fallback, lv_color_white(), 0);
    scene_buttons[index].icon = lv_img_create(button);
    scene_buttons[index].mask = (lv_img_dsc_t){
        .header = {.cf = LV_IMG_CF_ALPHA_2BIT, .w = 24, .h = 24},
        .data_size = MDI_ICON_BYTES, .data = scene_buttons[index].pixels,
    };
    lv_img_set_src(scene_buttons[index].icon, &scene_buttons[index].mask);
    lv_obj_set_style_img_recolor(scene_buttons[index].icon, lv_color_white(), 0);
    lv_obj_set_style_img_recolor_opa(scene_buttons[index].icon, LV_OPA_COVER, 0);
    lv_obj_align(scene_buttons[index].icon, LV_ALIGN_TOP_MID, 0, 6);
    scene_buttons[index].label = dashboard_label(button, "", &widget_bold_16,
                                                  LV_ALIGN_BOTTOM_MID, 0, -6);
    lv_obj_set_width(scene_buttons[index].label, SCENE_BUTTON_WIDTH - 10);
    lv_label_set_long_mode(scene_buttons[index].label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(scene_buttons[index].label, LV_TEXT_ALIGN_CENTER, 0);
    style_scene_button(&scene_buttons[index]);
}

static void refresh_home_photos(void)
{
    if (!home_visible) return;
    bool ready = *wanted_photo && !strcmp(wanted_photo, shown_photo);
    for (unsigned i = 0; i < HOME_AREA_COUNT; i++) {
        bool visible = ready && home_tiles[i].has_photo;
        lv_img_dsc_t *image = &home_tiles[i].photo;
        if (visible && !image->data) {
            image->data = heap_caps_malloc(HOME_TILE_WIDE * HOME_TILE_HEIGHT * sizeof(lv_color_t),
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
        visible = visible && image->data;
        if (visible) {
            unsigned width = home_tiles[i].width;
            unsigned crop_width = HOME_PHOTO_WIDTH;
            unsigned crop_height = HOME_PHOTO_HEIGHT;
            if (width * crop_height > HOME_TILE_HEIGHT * crop_width)
                crop_height = HOME_TILE_HEIGHT * crop_width / width;
            else
                crop_width = width * crop_height / HOME_TILE_HEIGHT;
            unsigned start_x = i % 4 * HOME_PHOTO_WIDTH + (HOME_PHOTO_WIDTH - crop_width) / 2;
            unsigned start_y = i / 4 * HOME_PHOTO_HEIGHT + (HOME_PHOTO_HEIGHT - crop_height) / 2;
            lv_color_t *pixels = (lv_color_t *)image->data;
            for (unsigned row = 0; row < HOME_TILE_HEIGHT; row++) {
                const lv_color_t *source = header_pixels + (start_y + row * crop_height / HOME_TILE_HEIGHT)
                                                          * DASHBOARD_WIDTH + start_x;
                for (unsigned col = 0; col < width; col++)
                    *pixels++ = source[col * crop_width / width];
            }
            lv_img_cache_invalidate_src(image);
            image->header.w = width;
            image->header.h = HOME_TILE_HEIGHT;
            image->data_size = width * HOME_TILE_HEIGHT * sizeof(lv_color_t);
            lv_img_set_src(home_tiles[i].image, image);
            lv_obj_invalidate(home_tiles[i].image);
        }
        home_visibility(home_tiles[i].image, visible);
        home_visibility(home_tiles[i].icon, !visible && home_tiles[i].has_icon);
        home_visibility(home_tiles[i].fallback, !visible && !home_tiles[i].has_icon);
    }
}

static void title_maintenance(lv_event_t *event)
{
    static uint32_t pressed_at;
    static bool holding;
    static bool opened_on_hold;
    switch (lv_event_get_code(event)) {
    case LV_EVENT_PRESSED:
        pressed_at = lv_tick_get();
        holding = true;
        opened_on_hold = false;
        break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
        holding = false;
        break;
    case LV_EVENT_PRESSING:
        if (holding && lv_tick_elaps(pressed_at) >= 5000) {
            holding = false;
            opened_on_hold = true;
            lv_indev_t *input = lv_indev_get_act();
            if (input) lv_indev_wait_release(input);
            maintenance_open(event);
        }
        break;
    case LV_EVENT_SHORT_CLICKED:
        if (home_visible && !opened_on_hold) maintenance_open(event);
        break;
    default:
        break;
    }
}

static void dashboard(void)
{
    scene_buttons = heap_caps_calloc(SCENE_COUNT, sizeof(*scene_buttons), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    paint_dashboard_background();
    area_title = dashboard_label(panel_root, cfg_data.id, &lv_font_montserrat_32, LV_ALIGN_TOP_LEFT, 24, 16);
    lv_obj_set_size(area_title, 280, 43);
    lv_label_set_long_mode(area_title, LV_LABEL_LONG_DOT);
    lv_obj_add_flag(area_title, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(area_title, title_maintenance, LV_EVENT_ALL, NULL);
    area_icon = lv_img_create(panel_root);
    area_icon_pixels = heap_caps_calloc(1, HOME_ICON_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (area_icon_pixels) {
        area_icon_mask.data = area_icon_pixels;
        lv_img_set_src(area_icon, &area_icon_mask);
    }
    lv_obj_set_style_img_recolor(area_icon, lv_color_hex(0xf5f8ff), 0);
    lv_obj_align(area_icon, LV_ALIGN_TOP_LEFT, 24, 11);
    home_visibility(area_icon, false);
    connection_label = dashboard_label(panel_root, "", &lv_font_montserrat_14, LV_ALIGN_TOP_RIGHT, -26, 50);

    for (unsigned i = 0; i < 2; i++) {
        nav_buttons[i] = dashboard_button(panel_root, 60, 46, navigate_area, i);
        lv_obj_align(nav_buttons[i], LV_ALIGN_TOP_RIGHT, -88 + i * 64, 4);
        dashboard_label(nav_buttons[i], i ? LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT,
                        &lv_font_montserrat_18, LV_ALIGN_CENTER, 0, 0);
        set_enabled(nav_buttons[i], false);
        home_visibility(nav_buttons[i], false);
    }

    home_button = dashboard_button(panel_root, HOME_NAV_SIZE, HOME_NAV_SIZE, navigate_area, 2);
    lv_obj_align(home_button, LV_ALIGN_TOP_RIGHT, HEADER_NAV_RIGHT, HEADER_NAV_TOP);
    dashboard_label(home_button, LV_SYMBOL_LIST, &lv_font_montserrat_18, LV_ALIGN_CENTER, 0, 0);
    home_visibility(home_button, false);

    home_scenes_button = dashboard_button(panel_root, HOME_NAV_SIZE, HOME_NAV_SIZE, navigate_area, HOME_SCENES_NAV);
    lv_obj_align(home_scenes_button, LV_ALIGN_TOP_RIGHT, HEADER_NAV_RIGHT, HEADER_NAV_TOP);
    home_scenes_fallback = dashboard_label(home_scenes_button, LV_SYMBOL_LIST, &lv_font_montserrat_18,
                                           LV_ALIGN_CENTER, 0, 0);
    home_scenes_icon = lv_img_create(home_scenes_button);
    lv_img_set_src(home_scenes_icon, &home_scenes_mask);
    lv_obj_set_style_img_recolor(home_scenes_icon, lv_color_white(), 0);
    lv_obj_set_style_img_recolor_opa(home_scenes_icon, LV_OPA_COVER, 0);
    lv_obj_center(home_scenes_icon);
    home_visibility(home_scenes_button, false);

    tab_row = lv_obj_create(panel_root);
    lv_obj_remove_style_all(tab_row);
    lv_obj_set_size(tab_row, 430, 52);
    lv_obj_align(tab_row, LV_ALIGN_TOP_MID, 0, 68);
    lv_obj_add_flag(tab_row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(tab_row, LV_DIR_HOR);
    lv_obj_set_flex_flow(tab_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(tab_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(tab_row, 8, 0);
    lv_color_t icon_color = panel_palette()->t1;
    for (unsigned kind = 0; kind < WIDGET_DIMMER; kind++) {
        if (widget_tab(kind) != kind) continue;
        lv_obj_t *tab = dashboard_button(tab_row, 64, 48, select_tab, kind);
        tabs[kind] = tab;
        if (kind == WIDGET_MEDIA) {
            dashboard_label(tab, LV_SYMBOL_AUDIO, &lv_font_montserrat_22, LV_ALIGN_CENTER, 0, 0);
        } else if (kind == WIDGET_SWITCH) {
            lv_obj_align(hub_ico_add(tab,HUB_ICO_PLUG,icon_color,20),LV_ALIGN_CENTER,-11,0);
            lv_obj_align(hub_ico_add(tab,HUB_ICO_FAN,icon_color,20),LV_ALIGN_CENTER,11,0);
        } else {
            lv_obj_center(hub_ico_add(tab,icon_for_widget(kind,false),icon_color,23));
        }
        lv_obj_add_flag(tab, LV_OBJ_FLAG_HIDDEN);
    }

    widget_grid = lv_obj_create(panel_root);
    lv_obj_remove_style_all(widget_grid);
    lv_obj_set_size(widget_grid, 430, WIDGET_GRID_HEIGHT);
    lv_obj_align(widget_grid, LV_ALIGN_TOP_MID, 0, DASHBOARD_HEADER_HEIGHT);
    lv_obj_add_flag(widget_grid, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(widget_grid, LV_DIR_VER);
    lv_obj_set_flex_flow(widget_grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(widget_grid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_top(widget_grid, 8, 0);
    lv_obj_set_style_pad_column(widget_grid, 12, 0);
    lv_obj_set_style_pad_row(widget_grid, 12, 0);
    for (unsigned slot = 0; slot < WIDGET_COUNT; slot++) make_widget_tile(widget_grid, slot);
    empty_label = dashboard_label(panel_root, "Add widgets in Panel Manager", &lv_font_montserrat_18,
                                  LV_ALIGN_CENTER, 0, 0);
    home_grid = lv_obj_create(panel_root);
    lv_obj_remove_style_all(home_grid);
    lv_obj_set_size(home_grid, 430, 399);
    lv_obj_align(home_grid, LV_ALIGN_TOP_MID, 0, 68);
    lv_obj_set_flex_flow(home_grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(home_grid, 10, 0);
    lv_obj_set_style_pad_row(home_grid, 10, 0);
    lv_obj_set_scroll_dir(home_grid, LV_DIR_VER);
    lv_obj_add_flag(home_grid, LV_OBJ_FLAG_SCROLLABLE);
    for (unsigned i = 0; i < HOME_AREA_COUNT; i++) {
        lv_obj_t *button = dashboard_button(home_grid, HOME_TILE_NARROW, HOME_TILE_HEIGHT, navigate_area, i + 3);
        home_tiles[i].button = button;
        home_tiles[i].width = HOME_TILE_NARROW;
        lv_obj_set_style_pad_all(button, 0, 0);
        lv_obj_set_style_clip_corner(button, true, 0);
        // Keep the button and its cropped photo the same size while pressed.
        lv_obj_set_style_transform_width(button, 0, LV_STATE_PRESSED);
        lv_obj_set_style_transform_height(button, 0, LV_STATE_PRESSED);
        home_tiles[i].photo = (lv_img_dsc_t){
            .header = {.cf = LV_IMG_CF_TRUE_COLOR},
        };
        home_tiles[i].image = lv_img_create(button);
        lv_obj_center(home_tiles[i].image);
        lv_obj_set_style_img_recolor(home_tiles[i].image, lv_color_black(), 0);
        lv_obj_set_style_img_recolor_opa(home_tiles[i].image, LV_OPA_50, 0);
        lv_obj_set_style_img_recolor_opa(home_tiles[i].image, LV_OPA_60, LV_STATE_PRESSED);
        lv_obj_add_event_cb(button, home_photo_press_feedback, LV_EVENT_PRESSED, home_tiles[i].image);
        lv_obj_add_event_cb(button, home_photo_press_feedback, LV_EVENT_RELEASED, home_tiles[i].image);
        lv_obj_add_event_cb(button, home_photo_press_feedback, LV_EVENT_PRESS_LOST, home_tiles[i].image);
        home_tiles[i].fallback = dashboard_label(button, LV_SYMBOL_DIRECTORY, &lv_font_montserrat_36,
                                                 LV_ALIGN_TOP_MID, 0, 21);
        home_tiles[i].icon = lv_img_create(button);
        home_tiles[i].icon_pixels = heap_caps_calloc(1, HOME_ICON_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        home_tiles[i].mask = (lv_img_dsc_t){
            .header = {.cf = LV_IMG_CF_ALPHA_2BIT, .w = HOME_ICON_SIZE, .h = HOME_ICON_SIZE},
            .data_size = HOME_ICON_BYTES, .data = home_tiles[i].icon_pixels,
        };
        if (home_tiles[i].icon_pixels) lv_img_set_src(home_tiles[i].icon, &home_tiles[i].mask);
        lv_obj_set_style_img_recolor(home_tiles[i].icon, lv_color_hex(0xf5f8ff), 0);
        lv_obj_align(home_tiles[i].icon, LV_ALIGN_TOP_MID, 0, 15);
        home_tiles[i].title = dashboard_label(button, "", &lv_font_montserrat_18,
                                              LV_ALIGN_BOTTOM_MID, 0, -7);
        lv_label_set_long_mode(home_tiles[i].title, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(home_tiles[i].title, LV_TEXT_ALIGN_CENTER, 0);
    }
    home_visibility(home_grid, false);
}

static bool apply_dashboard_theme(const char *id)
{
    for (unsigned index = 0; index < sizeof(panel_themes) / sizeof(panel_themes[0]); index++) {
        if (strcmp(id, panel_themes[index].id)) continue;
        if (index == panel_theme_index) return false;
        panel_theme_index = index;
        display_write_setting("theme", index);
        paint_dashboard_background();
        for (unsigned i = 0; i < 2; i++) style_dashboard_button(nav_buttons[i]);
        style_dashboard_button(home_button);
        style_dashboard_button(home_scenes_button);
        for (unsigned i = 0; i < WIDGET_DIMMER; i++)
            if (tabs[i]) style_dashboard_button(tabs[i]);
        for (unsigned i = 0; i < HOME_AREA_COUNT; i++) style_dashboard_button(home_tiles[i].button);
        for (unsigned i = 0; scene_buttons && i < SCENE_COUNT; i++) {
            lv_obj_t *button = scene_buttons[i].button;
            if (!button) continue;
            style_scene_button(&scene_buttons[i]);
        }
        return true;
    }
    return false;
}

static void load_dashboard_theme(void)
{
    nvs_handle_t handle;
    if (nvs_open("pw_panel", NVS_READONLY, &handle) != ESP_OK) return;
    uint32_t index;
    if (nvs_get_u32(handle,"theme",&index) == ESP_OK &&
        index < sizeof(panel_themes) / sizeof(panel_themes[0])) panel_theme_index = index;
    nvs_close(handle);
}
