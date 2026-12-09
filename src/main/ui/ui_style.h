/*
 * ui_style.h — single source of truth for the Flight Tracker look.
 *
 * One restrained palette used by every screen and by the radar renderer,
 * so colours mean the same thing everywhere:
 *   - neutral greys/whites for text and structure
 *   - one radar green for the scope
 *   - amber only for "selected"
 *   - climb/descend/level/ground colours only for aircraft state
 */
#pragma once

#include "lvgl.h"

/* ---- surfaces ---- */
#define UI_C_BG          0x060A12   /* screen background            */
#define UI_C_SURFACE     0x0E1522   /* cards                        */
#define UI_C_SURFACE_HI  0x162033   /* buttons / pressed            */
#define UI_C_BORDER      0x1E2A3E   /* hairline card borders        */

/* ---- text ---- */
#define UI_C_TEXT        0xE6EDF5   /* primary values               */
#define UI_C_TEXT_2      0x8A97AB   /* labels / secondary           */
#define UI_C_TEXT_3      0x546178   /* captions / muted             */

/* ---- accents ---- */
#define UI_C_ACCENT      0x38BDF8   /* interactive / clock          */
#define UI_C_SELECT      0xFBBF24   /* selected aircraft (amber)    */
#define UI_C_OK          0x34D399   /* connected / fresh data       */
#define UI_C_WARN        0xFBBF24
#define UI_C_ERR         0xF87171   /* disconnected / stale         */

/* ---- radar scope ---- */
#define UI_C_SCOPE_BG    0x07130F   /* filled dial                  */
#define UI_C_SCOPE       0x2FBF71   /* rings, sweep                 */
#define UI_C_SCOPE_DIM   0x1C6B43   /* inner rings, grid            */
#define UI_C_SCOPE_TEXT  0x6EE7A8   /* compass + range labels       */

/* ---- aircraft state (legend + glyphs + climb value) ---- */
#define UI_C_CLIMB       0x4ADE80
#define UI_C_DESCEND     0xF87171
#define UI_C_LEVEL       0xE6EDF5
#define UI_C_GROUND      0x6B7280

/* ---- geometry ---- */
#define UI_RADIUS_CARD   8
#define UI_RADIUS_BTN    6
#define UI_PAD_CARD      10

/* ---- shared restyling helpers (ui_style.c) ---- */
void ui_style_screen(lv_obj_t *scr);
void ui_style_card(lv_obj_t *o);
void ui_style_btn(lv_obj_t *btn, bool primary);       /* primary = accent fill */
void ui_style_btn_danger(lv_obj_t *btn);              /* outlined, red text    */
void ui_style_switch(lv_obj_t *sw);
void ui_style_textarea(lv_obj_t *ta);
void ui_style_keyboard(lv_obj_t *kb);
void ui_style_text(lv_obj_t *label, const lv_font_t *font, uint32_t color);
