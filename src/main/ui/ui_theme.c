/*
 * ui_theme.c — display styles (Modern / Night / Amber / Daylight), aircraft
 * colour mode, auto-night schedule and live re-theming.
 *
 * Every colour in the UI and the radar renderer goes through g_ui_pal (see
 * ui_style.h), so switching theme = point g_ui_pal at another palette and
 * rebuild/restyle the screens. No reboot.
 */
#include <string.h>
#include "ui.h"
#include "ui_style.h"
#include "radar.h"
#include "main.h"
#include "platform.h"

extern lv_obj_t *ui_SwitchNightRow;   /* ui_Screen3.c */

/* ------------------------------------------------------------------ */
/* palettes                                                            */
/* ------------------------------------------------------------------ */
static const ui_palette_t PAL[UI_THEME_COUNT] = {
    [UI_THEME_MODERN] = {
        .bg = 0x060A12, .surface = 0x0E1522, .surface_hi = 0x162033, .border = 0x1E2A3E,
        .text = 0xE6EDF5, .text2 = 0x8A97AB, .text3 = 0x546178,
        .accent = 0x38BDF8, .accent_press = 0x0EA5E9, .on_accent = 0x060A12,
        .select = 0xFBBF24, .ok = 0x34D399, .err = 0xF87171,
        .danger_border = 0x7F2A2A, .danger_bg = 0x2A1414,
        .scope = 0x2FBF71, .scope_dim = 0x1C6B43, .scope_text = 0x6EE7A8,
        .climb = 0x4ADE80, .descend = 0xF87171, .level = 0xE6EDF5, .ground = 0x6B7280,
        .alt = { 0x22D3EE, 0x4ADE80, 0xFACC15, 0xFB923C, 0xF472B6 },
    },
    /* Night: green monochrome at low luminance, for a dark room.
       Meaning is carried by brightness instead of hue. */
    [UI_THEME_NIGHT] = {
        .bg = 0x000000, .surface = 0x020C04, .surface_hi = 0x051A09, .border = 0x0A2A12,
        .text = 0x3FBF5F, .text2 = 0x2A8A42, .text3 = 0x1A5A2A,
        .accent = 0x3FBF5F, .accent_press = 0x2A8A42, .on_accent = 0x000000,
        .select = 0x8CFFA8, .ok = 0x3FBF5F, .err = 0x8CFFA8,
        .danger_border = 0x1A5A2A, .danger_bg = 0x051A09,
        .scope = 0x2A9A48, .scope_dim = 0x0F4A20, .scope_text = 0x3FBF5F,
        .climb = 0x6FE08A, .descend = 0x2F8F4A, .level = 0xA6E8B4, .ground = 0x1F5A30,
        .alt = { 0x1F6A35, 0x2E9E4E, 0x4FC46C, 0x7FE596, 0xB6F5C4 },
    },
    /* Amber: retro monochrome phosphor. */
    [UI_THEME_AMBER] = {
        .bg = 0x080500, .surface = 0x140C02, .surface_hi = 0x201404, .border = 0x3A2608,
        .text = 0xFFB347, .text2 = 0xC7862E, .text3 = 0x7A521C,
        .accent = 0xFFB347, .accent_press = 0xC7862E, .on_accent = 0x080500,
        .select = 0xFFE3A8, .ok = 0xFFB347, .err = 0xFF6B3D,
        .danger_border = 0x6B2A12, .danger_bg = 0x2A1006,
        .scope = 0xE89A30, .scope_dim = 0x5E3E10, .scope_text = 0xFFB347,
        .climb = 0xFFD27A, .descend = 0xFF7A3D, .level = 0xFFE8C2, .ground = 0x7A521C,
        .alt = { 0x8A5A1A, 0xC7862E, 0xFFB347, 0xFFCF7F, 0xFFE8C2 },
    },
    /* Daylight: light surfaces for a bright room. */
    [UI_THEME_DAYLIGHT] = {
        .bg = 0xEEF1F5, .surface = 0xFFFFFF, .surface_hi = 0xE3E8EF, .border = 0xC9D1DC,
        .text = 0x0F172A, .text2 = 0x475569, .text3 = 0x7B8798,
        .accent = 0x0284C7, .accent_press = 0x0369A1, .on_accent = 0xFFFFFF,
        .select = 0xD97706, .ok = 0x059669, .err = 0xDC2626,
        .danger_border = 0xF0A3A3, .danger_bg = 0xFDECEC,
        .scope = 0x0F8A4A, .scope_dim = 0xA9D8BD, .scope_text = 0x0B6B3A,
        .climb = 0x16A34A, .descend = 0xDC2626, .level = 0x0F172A, .ground = 0x94A3B8,
        .alt = { 0x0891B2, 0x16A34A, 0xCA8A04, 0xEA580C, 0xDB2777 },
    },
};

static const char *NAMES[UI_THEME_COUNT] = { "Modern", "Night", "Amber", "Daylight" };

/* backlight, percent (see platform_set_backlight) */
#define BL_FULL  100
#define BL_NIGHT 25

const ui_palette_t *g_ui_pal = &PAL[UI_THEME_MODERN];

static uint8_t s_theme      = UI_THEME_MODERN;   /* user's choice           */
static uint8_t s_effective  = UI_THEME_MODERN;   /* what is on screen        */
static bool    s_autoNight  = false;
static uint8_t s_colourMode = UI_COLOUR_CLIMB;
static int     s_nightStart = 22 * 60;           /* minutes after midnight   */
static int     s_nightEnd   =  7 * 60;

/* ------------------------------------------------------------------ */
/* helpers                                                             */
/* ------------------------------------------------------------------ */
const char *UI_ThemeName(uint8_t t) { return t < UI_THEME_COUNT ? NAMES[t] : "?"; }
uint8_t UI_ThemeGet(void)       { return s_theme; }
uint8_t UI_ThemeEffective(void) { return s_effective; }
bool    UI_AutoNightGet(void)   { return s_autoNight; }
uint8_t UI_ColourModeGet(void)  { return s_colourMode; }

uint32_t UI_AltitudeColour(float alt_m)
{
    /* bands: <5k ft, 5-15k, 15-25k, 25-35k, >35k */
    float ft = alt_m * 3.28084f;
    int b = ft < 5000 ? 0 : ft < 15000 ? 1 : ft < 25000 ? 2 : ft < 35000 ? 3 : 4;
    return g_ui_pal->alt[b];
}

static uint8_t compute_effective(void);
static void apply_now(void);

static bool in_night_window(void)
{
    char hm[8];
    if (!platform_localtime_hm(hm, sizeof(hm))) return false;   /* clock not synced */
    int now = ((hm[0] - '0') * 10 + (hm[1] - '0')) * 60 + (hm[3] - '0') * 10 + (hm[4] - '0');
    if (s_nightStart == s_nightEnd) return false;                /* empty window */
    if (s_nightStart > s_nightEnd)                               /* crosses midnight */
        return now >= s_nightStart || now < s_nightEnd;
    return now >= s_nightStart && now < s_nightEnd;
}

void UI_NightWindowGet(int *start_min, int *end_min)
{
    if (start_min) *start_min = s_nightStart;
    if (end_min)   *end_min   = s_nightEnd;
}

void UI_NightWindowStep(bool start, int dir)
{
    int *v = start ? &s_nightStart : &s_nightEnd;
    *v = ((*v + dir * UI_NIGHT_STEP_MIN) % 1440 + 1440) % 1440;
    platform_storage_set_i32("ui", start ? "nstart" : "nend", *v);
    uint8_t eff = compute_effective();
    if (eff != s_effective) { s_effective = eff; apply_now(); }
    if (ui_Screen3) ui_Screen3_refresh_night();      /* whoever changed it */
}

static uint8_t compute_effective(void)
{
    if (s_autoNight && in_night_window()) return UI_THEME_NIGHT;
    return s_theme;
}

/* ------------------------------------------------------------------ */
/* live apply                                                          */
/* ------------------------------------------------------------------ */
static void copy_label(lv_obj_t *l, char *buf, size_t n)
{
    buf[0] = '\0';
    if (l) { strncpy(buf, lv_label_get_text(l), n - 1); buf[n - 1] = '\0'; }
}

/* Rebuild Screen1 with the current palette, carrying over the state that
   is only written on events (Wi-Fi name/status, IP, dialogs). */
static void rebuild_screen1(void)
{
    extern lv_obj_t *ui_LabelWaitingBanner;
    char wifi[48], conn[24], ip[24];
    copy_label(uic_LabelWifiName, wifi, sizeof(wifi));
    copy_label(uic_LabelConnection, conn, sizeof(conn));
    copy_label(uic_LabelIPData, ip, sizeof(ip));
    bool dlg    = uic_DialogConfigReq && !lv_obj_has_flag(uic_DialogConfigReq, LV_OBJ_FLAG_HIDDEN);
    bool banner = ui_LabelWaitingBanner && !lv_obj_has_flag(ui_LabelWaitingBanner, LV_OBJ_FLAG_HIDDEN);

    /* never delete the active screen: park on a blank one meanwhile */
    lv_obj_t *park = NULL;
    if (lv_scr_act() == ui_Screen1) {
        park = lv_obj_create(NULL);
        lv_obj_set_style_bg_color(park, lv_color_hex(UI_C_BG), 0);
        lv_scr_load(park);
    }

    ui_Screen1_screen_destroy();
    ui_Screen1_screen_init();

    if (wifi[0]) lv_label_set_text(uic_LabelWifiName, wifi);
    if (ip[0])   lv_label_set_text(uic_LabelIPData, ip);
    if (conn[0]) {
        lv_label_set_text(uic_LabelConnection, conn);
        lv_obj_set_style_text_color(uic_LabelConnection,
            lv_color_hex(strcmp(conn, "Connected") == 0 ? UI_C_OK : UI_C_ERR), 0);
    }
    if (dlg)    lv_obj_clear_flag(uic_DialogConfigReq, LV_OBJ_FLAG_HIDDEN);
    if (banner) lv_obj_clear_flag(ui_LabelWaitingBanner, LV_OBJ_FLAG_HIDDEN);

    Radar_AttachToObject(uic_Imageradar);
    AppState_AircraftUiTimerCb(NULL);   /* selection, panel, age, clock */
    Radar_Refresh();

    if (park) {
        lv_scr_load(ui_Screen1);
        lv_obj_del(park);
    }
}

static void apply_now(void)
{
    g_ui_pal = &PAL[s_effective];
    platform_set_backlight(s_effective == UI_THEME_NIGHT ? BL_NIGHT : BL_FULL);
    if (!ui_Screen1) return;            /* called before ui_init(): nothing built yet */

    rebuild_screen1();
    ui_Screen2_apply_style();
    ui_Screen3_apply_style();
}

/* ------------------------------------------------------------------ */
/* public API                                                          */
/* ------------------------------------------------------------------ */
void UI_ThemeLoad(void)
{
    uint8_t v;
    if (platform_storage_get_u8("ui", "theme", &v) && v < UI_THEME_COUNT) s_theme = v;
    if (platform_storage_get_u8("ui", "night", &v)) s_autoNight = v != 0;
    if (platform_storage_get_u8("ui", "colour", &v) && v <= UI_COLOUR_ALTITUDE) s_colourMode = v;
    int32_t m;
    if (platform_storage_get_i32("ui", "nstart", &m) && m >= 0 && m < 1440) s_nightStart = (int)m;
    if (platform_storage_get_i32("ui", "nend",   &m) && m >= 0 && m < 1440) s_nightEnd   = (int)m;
    s_effective = compute_effective();
    g_ui_pal = &PAL[s_effective];
    platform_set_backlight(s_effective == UI_THEME_NIGHT ? BL_NIGHT : BL_FULL);
}

void UI_ThemeSet(uint8_t theme)
{
    if (theme >= UI_THEME_COUNT) return;
    s_theme = theme;
    platform_storage_set_u8("ui", "theme", theme);
    uint8_t eff = compute_effective();
    if (eff != s_effective) { s_effective = eff; apply_now(); }
    else ui_Screen3_apply_style();      /* refresh selection highlight only */
}

void UI_AutoNightSet(bool on)
{
    s_autoNight = on;
    platform_storage_set_u8("ui", "night", on ? 1 : 0);
    uint8_t eff = compute_effective();
    if (eff != s_effective) { s_effective = eff; apply_now(); }
    if (ui_Screen3) {
        if (on) lv_obj_add_state(ui_SwitchNightRow, LV_STATE_CHECKED);
        else    lv_obj_clear_state(ui_SwitchNightRow, LV_STATE_CHECKED);
        ui_Screen3_refresh_night();
    }
}

void UI_ColourModeSet(uint8_t mode)
{
    if (mode > UI_COLOUR_ALTITUDE || mode == s_colourMode) return;
    s_colourMode = mode;
    platform_storage_set_u8("ui", "colour", mode);
    apply_now();                        /* legend on Screen1 changes */
}

static void night_timer_cb(lv_timer_t *t)
{
    (void)t;
    uint8_t eff = compute_effective();
    if (eff != s_effective) { s_effective = eff; apply_now(); }
}

void UI_ThemeStartTimer(void)
{
    lv_timer_create(night_timer_cb, 30000, NULL);
    night_timer_cb(NULL);               /* clock may already be synced */
}
