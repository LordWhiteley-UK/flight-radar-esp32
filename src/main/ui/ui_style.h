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

/* ---- runtime palette (see ui_theme.c for the four themes) ---- */
typedef struct {
    uint32_t bg, surface, surface_hi, border;          /* surfaces          */
    uint32_t text, text2, text3;                       /* text              */
    uint32_t accent, accent_press, on_accent;          /* interactive       */
    uint32_t select, ok, err, danger_border, danger_bg;
    uint32_t scope, scope_dim, scope_text;             /* radar             */
    uint32_t climb, descend, level, ground;            /* aircraft state    */
    uint32_t alt[5];                                   /* altitude bands    */
} ui_palette_t;

extern const ui_palette_t *g_ui_pal;

#define UI_C_BG            (g_ui_pal->bg)
#define UI_C_SURFACE       (g_ui_pal->surface)
#define UI_C_SURFACE_HI    (g_ui_pal->surface_hi)
#define UI_C_BORDER        (g_ui_pal->border)
#define UI_C_TEXT          (g_ui_pal->text)
#define UI_C_TEXT_2        (g_ui_pal->text2)
#define UI_C_TEXT_3        (g_ui_pal->text3)
#define UI_C_ACCENT        (g_ui_pal->accent)
#define UI_C_ACCENT_PRESS  (g_ui_pal->accent_press)
#define UI_C_ON_ACCENT     (g_ui_pal->on_accent)
#define UI_C_SELECT        (g_ui_pal->select)
#define UI_C_OK            (g_ui_pal->ok)
#define UI_C_WARN          (g_ui_pal->select)
#define UI_C_ERR           (g_ui_pal->err)
#define UI_C_DANGER_BORDER (g_ui_pal->danger_border)
#define UI_C_DANGER_BG     (g_ui_pal->danger_bg)
#define UI_C_SCOPE         (g_ui_pal->scope)
#define UI_C_SCOPE_DIM     (g_ui_pal->scope_dim)
#define UI_C_SCOPE_TEXT    (g_ui_pal->scope_text)
#define UI_C_CLIMB         (g_ui_pal->climb)
#define UI_C_DESCEND       (g_ui_pal->descend)
#define UI_C_LEVEL         (g_ui_pal->level)
#define UI_C_GROUND        (g_ui_pal->ground)

/* ---- themes / options (ui_theme.c) ---- */
enum { UI_THEME_MODERN = 0, UI_THEME_NIGHT, UI_THEME_AMBER, UI_THEME_DAYLIGHT, UI_THEME_COUNT };
enum { UI_COLOUR_CLIMB = 0, UI_COLOUR_ALTITUDE = 1 };

#define UI_NIGHT_STEP_MIN   30    /* night-window stepper granularity */

void        UI_ThemeLoad(void);            /* read NVS; call before ui_init()          */
void        UI_ThemeStartTimer(void);      /* auto-night check; call after ui_init()   */
uint8_t     UI_ThemeGet(void);             /* user's chosen theme                      */
uint8_t     UI_ThemeEffective(void);       /* what is shown (auto-night may override)  */
void        UI_ThemeSet(uint8_t theme);    /* save + apply live                        */
bool        UI_AutoNightGet(void);
void        UI_AutoNightSet(bool on);
void        UI_NightWindowGet(int *start_min, int *end_min);   /* minutes after midnight */
void        UI_NightWindowStep(bool start, int dir);           /* +/- one step, save, re-evaluate */
uint8_t     UI_ColourModeGet(void);
void        UI_ColourModeSet(uint8_t mode);
const char *UI_ThemeName(uint8_t theme);
uint32_t    UI_AltitudeColour(float altitude_m);   /* band colour for altitude mode */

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
