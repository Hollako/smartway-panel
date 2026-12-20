// Portworld YC-SM43P Gen 1 room widget helpers (Apache-2.0).
// Source: main/hub_ui/pages/hub_room_ui.c at 4ec772285bb89dae4a3a8cf6c3e2c1d88e487e6d.
// Wiring adapted for SmartWay HA bindings. See PORTWORLD-LICENSE.txt.
#pragma once
#include "hub_theme.h"
#include "hub_ui.h"
#include "hub_icons.h"
#include "hub_font.h"

LV_FONT_DECLARE(widget_bold_14);
LV_FONT_DECLARE(widget_bold_16);
LV_FONT_DECLARE(widget_bold_22);
LV_FONT_DECLARE(widget_bold_24);
LV_FONT_DECLARE(widget_bold_32);

static const lv_font_t *widget_body_font(void)
{
    static lv_font_t font;
    if (!font.fallback) {
        const lv_font_t *body = hub_font();
        font = widget_bold_16;
        font.fallback = body;
        font.line_height = body->line_height;
        font.base_line = body->base_line;
    }
    return &font;
}

static const struct {
    const char *id;
    uint32_t deep, card, control, elevated, line, muted, accent, selected, ink;
    uint32_t glow;
    unsigned glow_center_x;
} panel_themes[] = {
    {"slate",    0x0b1422, 0x18273a, 0x23354b, 0x30445d, 0x3b516b, 0xa1b3cb, 0x83b4f5, 0x366299, 0x091a30,
                 0x1b3453, 38},
    {"graphite", 0x111313, 0x222525, 0x303434, 0x424747, 0x474d4d, 0xb6c1bc, 0xc8f46c, 0x4a5d25, 0x1b260c,
                 0x252928, 120},
    {"warm",     0x191412, 0x2b2320, 0x3b302b, 0x4f4138, 0x58483e, 0xc9b4a4, 0xeab478, 0x734923, 0x2b190b,
                 0x3b2b20, 440},
    {"teal",     0x081c1e, 0x102e32, 0x184046, 0x23525a, 0x346470, 0xa5c9c8, 0x56ead7, 0x226d69, 0x062c29,
                 0x155254, 120},
};
static unsigned panel_theme_index;

static const hub_palette_t *panel_palette(void)
{
    static hub_palette_t palette;
    unsigned index = panel_theme_index;
    if (palette.name != panel_themes[index].id) {
        palette = *hub_palette();
        palette.bg_deep = lv_color_hex(panel_themes[index].deep);
        palette.bg_base = palette.bg_deep;
        palette.bg_card = lv_color_hex(panel_themes[index].card);
        palette.bg_card2 = lv_color_hex(panel_themes[index].control);
        palette.bg_elev = lv_color_hex(panel_themes[index].elevated);
        palette.line = lv_color_hex(panel_themes[index].line);
        palette.t3 = lv_color_hex(panel_themes[index].muted);
        palette.accent = lv_color_hex(panel_themes[index].accent);
        palette.accent2 = lv_color_hex(panel_themes[index].selected);
        palette.ink_on = lv_color_hex(panel_themes[index].ink);
        palette.name = panel_themes[index].id;
    }
    return &palette;
}

typedef enum {
    ROOM_TILE_SINGLE = 0, /**< n=1 单个 */
    ROOM_TILE_TALL = 1,   /**< n=2 二分 / n=3 三分 — full width */
    ROOM_TILE_WIDE = 2,   /**< n=5 index0 — full-width top */
    ROOM_TILE_HALF = 3    /**< n=4 / n=5 rest / n=6 — half width */
} room_tile_t;

typedef struct {
    lv_coord_t pad;
    lv_coord_t gap;
    lv_coord_t badge;
    lv_coord_t ico;
    lv_coord_t pwr;
    lv_coord_t pwr_ico;
    lv_coord_t ctrl_h;
    lv_coord_t ctrl_ico;
    lv_coord_t step;
    lv_coord_t slider_h;
    bool use_spacer; /**< SINGLE: push footer down */
    bool big_value;  /**< larger temp / value font */
} room_tile_metrics_t;

/** Per-cell slot from page count + index (Smart-LVGL `lv_nt_slot_from`). */
static room_tile_t tile_for_slot(int n, int index)
{
    if (n <= 1) {
        return ROOM_TILE_SINGLE;
    }
    if (n == 5 && index == 0) {
        return ROOM_TILE_WIDE;
    }
    if (n == 2 || n == 3) {
        return ROOM_TILE_TALL;
    }
    return ROOM_TILE_HALF;
}

static void tile_metrics(room_tile_t t, room_tile_metrics_t *m)
{
    /* Tuned from Smart-LVGL lv_nt_slot_metrics + 480 budget. */
    static const room_tile_metrics_t k_tab[] = {
        /* SINGLE */ { 16, 14, 52, 28, 48, 22, 52, 22, 48, 18, true,  true  },
        /* TALL   */ { 12, 10, 44, 24, 40, 18, 44, 18, 40, 14, false, true  },
        /* WIDE   */ { 12, 8,  42, 22, 42, 18, 42, 18, 40, 14, false, true  },
        /* HALF   */ { 10, 8,  36, 20, 36, 16, 36, 16, 34, 12, false, false },
    };
    *m = k_tab[(int)t];
}

typedef struct {
    lv_coord_t card_r;
    lv_coord_t badge_r;
    lv_coord_t pwr_r;
    lv_coord_t ctrl_r;
    bool zen_hairline;
} tw_chrome_t;

static void tw_chrome(tw_chrome_t *c)
{
    const hub_palette_t *p = panel_palette();
    const char *n = p->name ? p->name : "";
    memset(c, 0, sizeof(*c));
    c->card_r = p->radius;
    c->badge_r = 12;
    c->pwr_r = LV_RADIUS_CIRCLE;
    c->ctrl_r = 12;

    if (strcmp(n, "zen") == 0) {
        c->card_r = 0;
        c->badge_r = 0;
        c->pwr_r = 0;
        c->ctrl_r = 0;
        c->zen_hairline = true;
    } else if (strcmp(n, "bloom") == 0) {
        /* FE bloom: pill everything, no left accent bar */
        c->card_r = 28;
        c->badge_r = LV_RADIUS_CIRCLE;
        c->pwr_r = LV_RADIUS_CIRCLE;
        c->ctrl_r = LV_RADIUS_CIRCLE;
    } else if (strcmp(n, "metro") == 0) {
        c->card_r = 0;
        c->badge_r = 0;
        c->pwr_r = 0;
        c->ctrl_r = 0;
    } else if (strcmp(n, "ink") == 0) {
        c->card_r = 4;
        c->badge_r = 0;
        c->pwr_r = 0;
        c->ctrl_r = 0;
    } else if (strcmp(n, "pulse") == 0) {
        c->card_r = 0;
        c->badge_r = 0;
        c->pwr_r = 0;
        c->ctrl_r = 0;
    } else if (strcmp(n, "dusk") == 0) {
        c->badge_r = 14;
        c->pwr_r = 14;
        c->ctrl_r = 14;
    } else if (strcmp(n, "slate") == 0 || strcmp(n, "graphite") == 0 ||
               strcmp(n, "warm") == 0 || strcmp(n, "teal") == 0) {
        c->badge_r = 10;
        c->ctrl_r = 10;
    } else if (strcmp(n, "sand") == 0 || strcmp(n, "forest") == 0 || strcmp(n, "ocean") == 0) {
        c->badge_r = 12;
        c->ctrl_r = 12;
    }
}

static void style_card(lv_obj_t *obj, bool active)
{
    const hub_palette_t *p = panel_palette();
    const char *n = p->name ? p->name : "";
    tw_chrome_t ch;
    tw_chrome(&ch);

    hub_apply_card(obj, false);
    lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_FULL, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_color(obj, active ? p->accent : p->line, 0);
    lv_obj_set_style_radius(obj, ch.card_r, 0);

    if (ch.zen_hairline) {
        lv_obj_set_style_radius(obj, 0, 0);
        lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(obj, 0, 0);
        lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_border_width(obj, 1, 0);
        lv_obj_set_style_border_color(obj, active ? p->t1 : p->line, 0);
        lv_obj_set_style_pad_ver(obj, 14, 0);
        lv_obj_set_style_pad_hor(obj, 4, 0);
        lv_obj_set_style_shadow_width(obj, 0, 0);
        return;
    }

    lv_obj_set_style_pad_all(obj, 10, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);

    if (strcmp(n, "bloom") == 0) {
        /* Soft frosted card — FE .w bloom */
        lv_obj_set_style_bg_color(obj, p->bg_card, 0);
        lv_obj_set_style_border_width(obj, 1, 0);
        lv_obj_set_style_border_color(obj, lv_color_make(255, 255, 255), 0);
        lv_obj_set_style_border_opa(obj, LV_OPA_60, 0);
        lv_obj_set_style_shadow_width(obj, 18, 0);
        lv_obj_set_style_shadow_opa(obj, LV_OPA_20, 0);
        lv_obj_set_style_shadow_ofs_y(obj, 6, 0);
        lv_obj_set_style_shadow_color(obj, lv_color_make(90, 60, 80), 0);
        if (active) {
            lv_obj_set_style_bg_color(obj, lv_color_mix(p->accent, p->bg_card, LV_OPA_30), 0);
            lv_obj_set_style_border_color(obj, lv_color_mix(p->accent, p->line, LV_OPA_50), 0);
            lv_obj_set_style_border_opa(obj, LV_OPA_COVER, 0);
        }
        return;
    }
    if (strcmp(n, "metro") == 0) {
        lv_obj_set_style_border_width(obj, 0, 0);
        lv_obj_set_style_shadow_width(obj, 0, 0);
        lv_obj_set_style_bg_color(obj, active ? lv_color_make(58, 58, 58)
                                              : lv_color_make(45, 45, 45), 0);
        return;
    }
    if (strcmp(n, "ink") == 0) {
        lv_obj_set_style_bg_color(obj, active ? lv_color_make(17, 17, 17) : p->bg_card, 0);
        lv_obj_set_style_border_width(obj, active ? 1 : 1, 0);
        lv_obj_set_style_border_color(obj, active ? p->accent : p->line, 0);
        lv_obj_set_style_shadow_width(obj, 0, 0);
        return;
    }
    if (strcmp(n, "pulse") == 0) {
        lv_obj_set_style_bg_color(obj, p->bg_card, 0);
        lv_obj_set_style_border_width(obj, 1, 0);
        lv_obj_set_style_border_color(obj, active ? p->accent : p->line, 0);
        lv_obj_set_style_shadow_width(obj, 0, 0);
        return;
    }
    if (strcmp(n, "dusk") == 0) {
        lv_obj_set_style_bg_color(obj, p->bg_card, 0);
        lv_obj_set_style_border_width(obj, 1, 0);
        lv_obj_set_style_border_color(obj, lv_color_make(220, 200, 255), 0);
        lv_obj_set_style_border_opa(obj, LV_OPA_30, 0);
        lv_obj_set_style_shadow_width(obj, 20, 0);
        lv_obj_set_style_shadow_opa(obj, LV_OPA_30, 0);
        lv_obj_set_style_shadow_ofs_y(obj, 8, 0);
        if (active) {
            lv_obj_set_style_border_color(obj, p->accent, 0);
            lv_obj_set_style_border_opa(obj, LV_OPA_COVER, 0);
        }
        return;
    }
    if (strcmp(n, "sand") == 0) {
        lv_obj_set_style_bg_color(obj, p->bg_card, 0);
        lv_obj_set_style_border_width(obj, 1, 0);
        lv_obj_set_style_border_color(obj, active ? p->accent : p->line, 0);
        lv_obj_set_style_shadow_width(obj, 14, 0);
        lv_obj_set_style_shadow_opa(obj, LV_OPA_20, 0);
        lv_obj_set_style_shadow_ofs_y(obj, 4, 0);
        lv_obj_set_style_shadow_color(obj, lv_color_make(60, 45, 30), 0);
        return;
    }
    if (strcmp(n, "forest") == 0) {
        lv_obj_set_style_bg_color(obj, active ? lv_color_mix(p->accent, p->bg_card, LV_OPA_20)
                                              : p->bg_card, 0);
        lv_obj_set_style_border_width(obj, active ? 1 : 1, 0);
        lv_obj_set_style_border_color(obj, active ? p->accent : p->line, 0);
        lv_obj_set_style_shadow_width(obj, 16, 0);
        lv_obj_set_style_shadow_opa(obj, LV_OPA_30, 0);
        return;
    }

    /* slate / ocean / default */
    lv_obj_set_style_bg_color(obj, active ? p->bg_card : p->bg_card, 0);
    if (active) {
        lv_obj_set_style_border_color(obj, p->accent, 0);
        lv_obj_set_style_border_width(obj, 1, 0);
        lv_obj_set_style_shadow_width(obj, 14, 0);
        lv_obj_set_style_shadow_opa(obj, LV_OPA_20, 0);
        lv_obj_set_style_shadow_ofs_y(obj, 4, 0);
        lv_obj_set_style_shadow_color(obj, p->t1, 0);
    }
}

static lv_obj_t *add_badge(lv_obj_t *cell, hub_ico_t ico, bool on, const room_tile_metrics_t *tm)
{
    const hub_palette_t *p = panel_palette();
    tw_chrome_t ch;
    tw_chrome(&ch);
    lv_obj_t *badge = lv_obj_create(cell);
    lv_obj_remove_style_all(badge);
    lv_obj_set_size(badge, tm->badge, tm->badge);
    lv_obj_set_style_radius(badge, ch.badge_r, 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(badge, on ? lv_color_mix(p->accent, p->bg_card, LV_OPA_20) : p->bg_card2, 0);
    lv_obj_clear_flag(badge, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    hub_ico_add(badge, ico, on ? p->accent : p->t3, tm->ico);
    lv_obj_center(lv_obj_get_child(badge, 0));
    return badge;
}

static lv_obj_t *add_pwr_btn(lv_obj_t *cell, bool on, unsigned action_index, const room_tile_metrics_t *tm)
{
    const hub_palette_t *p = panel_palette();
    tw_chrome_t ch;
    tw_chrome(&ch);
    lv_obj_t *btn = lv_btn_create(cell);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, tm->pwr, tm->pwr);
    lv_obj_set_style_radius(btn, ch.pwr_r, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(btn, on ? p->accent : p->bg_card2, 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_border_color(btn, p->line, 0);
    lv_obj_set_style_border_opa(btn, on ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    lv_obj_add_event_cb(btn, panel_click, LV_EVENT_CLICKED, (void *)(uintptr_t)action_index);
    hub_ico_add(btn, HUB_ICO_POWER, on ? p->ink_on : p->t2, tm->pwr_ico);
    lv_obj_center(lv_obj_get_child(btn, 0));
    return btn;
}

static lv_obj_t *mk_flex_row(lv_obj_t *par)
{
    lv_obj_t *row = lv_obj_create(par);
    lv_obj_remove_style_all(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return row;
}

static lv_obj_t *mk_title_lbl(lv_obj_t *par, const char *txt, lv_color_t c)
{
    lv_obj_t *l = lv_label_create(par);
    lv_label_set_text(l, txt);
    hub_style_label(l, c, widget_body_font());
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    /* width 0 + grow: works in both column (fill) and row (share leftover). */
    lv_obj_set_width(l, 0);
    lv_obj_set_flex_grow(l, 1);
    return l;
}

/** Flex grow spacer — mirrors Smart-LVGL `lv_nt_slot_apply_spacer`. */
static lv_obj_t *mk_spacer(lv_obj_t *par, bool grow)
{
    lv_obj_t *sp = lv_obj_create(par);
    lv_obj_remove_style_all(sp);
    lv_obj_set_width(sp, LV_PCT(100));
    lv_obj_clear_flag(sp, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    if (grow) {
        lv_obj_set_height(sp, LV_SIZE_CONTENT);
        lv_obj_set_flex_grow(sp, 1);
    } else {
        lv_obj_set_height(sp, 0);
        lv_obj_set_flex_grow(sp, 0);
        lv_obj_add_flag(sp, LV_OBJ_FLAG_HIDDEN);
    }
    return sp;
}

/** Prep room tile: no shadow (clips on 480), clip corners; column + spacer model. */
static void cell_prep(lv_obj_t *cell, bool on, const room_tile_metrics_t *tm)
{
    style_card(cell, on);
    lv_obj_set_style_shadow_width(cell, 0, 0);
    lv_obj_set_style_shadow_opa(cell, LV_OPA_TRANSP, 0);
    lv_obj_set_style_clip_corner(cell, true, 0);
    lv_obj_clear_flag(cell, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
    /* SINGLE packs from top (spacer fills). Others SPACE_BETWEEN like Smart-LVGL. */
    lv_obj_set_flex_align(cell,
                          tm->use_spacer ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(cell, tm->pad, 0);
    lv_obj_set_style_pad_row(cell, tm->gap, 0);
}


static void style_ctrl_btn(lv_obj_t *b, bool active, bool zen)
{
    const hub_palette_t *p = panel_palette();
    tw_chrome_t ch;
    tw_chrome(&ch);
    style_card(b, active);
    if (zen) {
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        if (active) {
            lv_obj_set_style_bg_color(b, p->t1, 0);
            lv_obj_set_style_border_color(b, p->t1, 0);
        } else {
            lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(b, 1, 0);
            lv_obj_set_style_border_side(b, LV_BORDER_SIDE_FULL, 0);
            lv_obj_set_style_border_color(b, p->line, 0);
        }
    } else if (p->name && strcmp(p->name, "metro") == 0) {
        lv_obj_set_style_border_width(b, 0, 0);
        lv_obj_set_style_bg_color(b, active ? lv_color_make(0, 188, 242)
                                            : lv_color_make(58, 58, 58), 0);
    }
    lv_obj_set_style_radius(b, ch.ctrl_r, 0);
}

static void style_dimmer_slider(lv_obj_t *sl, bool zen)
{
    const hub_palette_t *p = panel_palette();
    lv_obj_set_style_shadow_width(sl, 0, LV_PART_KNOB);
    if (zen) {
        lv_obj_set_style_radius(sl, 0, LV_PART_MAIN);
        lv_obj_set_style_radius(sl, 0, LV_PART_INDICATOR);
        lv_obj_set_style_radius(sl, 0, LV_PART_KNOB);
        lv_obj_set_style_bg_color(sl, lv_color_mix(p->t1, p->bg_deep, LV_OPA_10), LV_PART_MAIN);
        lv_obj_set_style_bg_color(sl, p->t1, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(sl, p->t1, LV_PART_KNOB);
        lv_obj_set_style_pad_ver(sl, 3, LV_PART_KNOB);
        lv_obj_set_style_width(sl, 3, LV_PART_KNOB);
    } else {
        lv_obj_set_style_bg_color(sl, p->bg_elev, LV_PART_MAIN);
        lv_obj_set_style_bg_color(sl, p->accent, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(sl, p->bg_card, LV_PART_KNOB);
        lv_obj_set_style_pad_all(sl, 3, LV_PART_KNOB);
    }
}
