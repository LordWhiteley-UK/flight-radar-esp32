/*
 * ui_style.c — shared restyling helpers so every screen uses the same
 * surfaces, buttons and controls (see ui_style.h for the palette).
 */
#include "ui_style.h"

void ui_style_screen(lv_obj_t *scr)
{
    lv_obj_set_style_bg_color(scr, lv_color_hex(UI_C_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(scr, lv_color_hex(UI_C_TEXT), 0);
}

void ui_style_card(lv_obj_t *o)
{
    lv_obj_set_style_bg_color(o, lv_color_hex(UI_C_SURFACE), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(UI_C_BORDER), 0);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, UI_RADIUS_CARD, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(UI_C_TEXT), 0);
}

void ui_style_btn(lv_obj_t *btn, bool primary)
{
    lv_obj_set_style_bg_color(btn, lv_color_hex(primary ? UI_C_ACCENT : UI_C_SURFACE_HI), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(primary ? UI_C_ACCENT_PRESS : UI_C_BORDER), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(btn, lv_color_hex(primary ? UI_C_ACCENT : UI_C_BORDER), 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_radius(btn, UI_RADIUS_BTN, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_text_color(btn, lv_color_hex(primary ? UI_C_ON_ACCENT : UI_C_TEXT), 0);
    lv_obj_set_style_text_font(btn, &lv_font_montserrat_14, 0);
}

void ui_style_btn_danger(lv_obj_t *btn)
{
    ui_style_btn(btn, false);
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(UI_C_DANGER_BORDER), 0);
    lv_obj_set_style_text_color(btn, lv_color_hex(UI_C_ERR), 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(UI_C_DANGER_BG), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_PRESSED);
}

void ui_style_switch(lv_obj_t *sw)
{
    lv_obj_set_style_bg_color(sw, lv_color_hex(UI_C_SURFACE_HI), LV_PART_MAIN);
    lv_obj_set_style_border_color(sw, lv_color_hex(UI_C_BORDER), LV_PART_MAIN);
    lv_obj_set_style_border_width(sw, 1, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, lv_color_hex(UI_C_ACCENT), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_hex(UI_C_TEXT), LV_PART_KNOB);
    lv_obj_set_style_pad_all(sw, -3, LV_PART_KNOB);
}

void ui_style_textarea(lv_obj_t *ta)
{
    lv_obj_set_style_bg_color(ta, lv_color_hex(UI_C_BG), 0);
    lv_obj_set_style_bg_opa(ta, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ta, lv_color_hex(UI_C_BORDER), 0);
    lv_obj_set_style_border_color(ta, lv_color_hex(UI_C_ACCENT), LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(ta, 1, 0);
    lv_obj_set_style_radius(ta, UI_RADIUS_BTN, 0);
    lv_obj_set_style_text_color(ta, lv_color_hex(UI_C_TEXT), 0);
    lv_obj_set_style_text_color(ta, lv_color_hex(UI_C_TEXT_3), LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_bg_color(ta, lv_color_hex(UI_C_ACCENT), LV_PART_CURSOR);
}

void ui_style_keyboard(lv_obj_t *kb)
{
    lv_obj_set_style_bg_color(kb, lv_color_hex(UI_C_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(kb, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(kb, lv_color_hex(UI_C_SURFACE_HI), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, lv_color_hex(UI_C_BORDER), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_text_color(kb, lv_color_hex(UI_C_TEXT), LV_PART_ITEMS);
    lv_obj_set_style_radius(kb, UI_RADIUS_BTN, LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(kb, 0, LV_PART_ITEMS);
}

void ui_style_text(lv_obj_t *label, const lv_font_t *font, uint32_t color)
{
    if (font) lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_opa(label, LV_OPA_COVER, 0);
}
