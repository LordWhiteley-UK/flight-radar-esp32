/* headless_main.c — render the Flight Tracker UI offscreen and dump PNG-ready PPMs.
 * usage: headless <replay.json> <outdir> [screen] [tapx tapy]
 *   screen: 1 = radar (default), 2 = wifi, 3 = settings
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lvgl.h"
#include "replay.h"
#include "ui.h"
#include "radar.h"
#include "opensky_client.h"
#include "main.h"
#include "platform.h"
#include "ui_style.h"
#include "airports.h"
#include "timezone.h"
#include "flight_info.h"
extern lv_obj_t *ui_ContainerSSIDs, *ui_DialogCoord, *ui_DialogConfigReq, *ui_LabelWaitingBanner;

uint32_t g_sim_ms = 1;
void wifi_connect_btn_cb(lv_event_t *e) { (void)e; }

#define W 800
#define H 480
static lv_color_t fb[W * H];
static lv_color_t drawbuf[W * H];
static int tap_x = -1, tap_y = -1, tap_down = 0;

static void flush_cb(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *px) {
    int w = a->x2 - a->x1 + 1;
    for (int y = a->y1; y <= a->y2; y++)
        memcpy(&fb[y * W + a->x1], &px[(y - a->y1) * w], w * sizeof(lv_color_t));
    lv_disp_flush_ready(d);
}
static void read_cb(lv_indev_drv_t *d, lv_indev_data_t *data) {
    (void)d; data->point.x = tap_x < 0 ? 0 : tap_x; data->point.y = tap_y < 0 ? 0 : tap_y;
    data->state = tap_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static void run_ms(int ms) { for (int i = 0; i < ms; i += 5) { g_sim_ms += 5; lv_tick_inc(5); lv_timer_handler(); } }
static void dump(const char *path) {
    FILE *f = fopen(path, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) { uint16_t c = fb[i].full;
        unsigned char rgb[3] = { ((c >> 11) & 31) * 255 / 31, ((c >> 5) & 63) * 255 / 63, (c & 31) * 255 / 31 };
        fwrite(rgb, 1, 3, f); }
    fclose(f);
}
static void predict_cb(lv_timer_t *t) { (void)t; Radar_PredictAircraft(); Radar_Refresh(); AppState_UpdateAgeLabel(); }

int main(int argc, char **argv) {
    if (argc < 3 || !replay_load(argv[1])) { fprintf(stderr, "usage: headless replay.json outdir [screen] [x y]\n"); return 1; }
    int screen = argc > 3 ? atoi(argv[3]) : 1;
    if (argc > 5) { tap_x = atoi(argv[4]); tap_y = atoi(argv[5]); }
    lv_init();
    static lv_disp_draw_buf_t db; lv_disp_draw_buf_init(&db, drawbuf, NULL, W * H);
    static lv_disp_drv_t dd; lv_disp_drv_init(&dd); dd.hor_res = W; dd.ver_res = H; dd.flush_cb = flush_cb; dd.draw_buf = &db; lv_disp_drv_register(&dd);
    static lv_indev_drv_t id; lv_indev_drv_init(&id); id.type = LV_INDEV_TYPE_POINTER; id.read_cb = read_cb; lv_indev_drv_register(&id);

    /* FT_THEME=0..3 and FT_COLOUR=0/1 pick the style for this render */
    UI_ThemeLoad();
    Airports_Load(); TimeZone_Load();
    if (getenv("FT_THEME"))  UI_ThemeSet((uint8_t)atoi(getenv("FT_THEME")));
    if (getenv("FT_COLOUR")) UI_ColourModeSet((uint8_t)atoi(getenv("FT_COLOUR")));
    ui_init();
    Radar_AttachToObject(uic_Imageradar);
    lv_obj_t *scr = screen == 2 ? ui_Screen2 : (screen == 3 || screen == 4) ? ui_Screen3 : ui_Screen1;
    if (screen == 2) {  /* fake scan results, styled like PopulateWifiList() */
        const char *n[] = {"HomeNet-5G  (-48 dBm)", "HomeNet  (-52 dBm)", "BT-Hub6  (-71 dBm)", "Garage  (-80 dBm)"};
        for (int i = 0; i < 4; i++) { lv_obj_t *b = lv_btn_create(ui_ContainerSSIDs); lv_obj_set_width(b, lv_pct(100)); lv_obj_set_height(b, 44);
            ui_style_btn(b, false); lv_obj_t *l = lv_label_create(b); lv_label_set_text(l, n[i]); lv_obj_center(l); }
    }
    if (screen == 4) lv_obj_clear_flag(ui_DialogCoord, LV_OBJ_FLAG_HIDDEN);
    if (screen == 5) { lv_obj_clear_flag(ui_DialogConfigReq, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(ui_LabelWaitingBanner, LV_OBJ_FLAG_HIDDEN); }
    lv_scr_load(scr);
    lv_timer_create(AppState_SweepTimerCb, 30, NULL);
    lv_timer_create(AppState_AircraftUiTimerCb, 500, NULL);
    lv_timer_create(predict_cb, 250, NULL);
    LoadUnits(); LoadTrail(); LoadRefreshInterval();
    float lat = 50.881130f, lon = -1.265500f, range = 50.0f;
    LoadRadarSettings(&lat, &lon, &range); SetRadarSettings(lat, lon, range);
    OpenSky_ParseAircraft(replay_json()); AppState_RecordApiUpdate();
    Radar_ReconcileSelection(); UpdateSelectedAircraftUI(); Radar_Refresh();
    if (getenv("FT_DEMO")) {   /* README screenshots: look connected */
        lv_label_set_text(uic_LabelConnection, "Connected");
        lv_obj_set_style_text_color(uic_LabelConnection, lv_color_hex(UI_C_OK), 0);
        lv_label_set_text(uic_LabelWifiName, "HomeWiFi");
        lv_label_set_text(uic_LabelIPData, "192.168.1.50");
    }
    run_ms(1500);
    if (tap_x >= 0) { tap_down = 1; run_ms(100); tap_down = 0; run_ms(1200);
        for (int n = getenv("FT_TAPS") ? atoi(getenv("FT_TAPS")) : 1; n > 1; n--) {   /* repeated taps */
            tap_down = 1; run_ms(100); tap_down = 0; run_ms(1200); } printf("selected %s\n", selectedIcao24); }
    if (getenv("FT_LIVE")) { FlightInfo_Service(); run_ms(600); }   /* real type/route lookup */
    char p[512]; snprintf(p, sizeof p, "%s/screen%d%s%s%s.ppm", argv[2], screen, tap_x >= 0 ? "_tap" : "",
                          getenv("FT_THEME") ? "_t" : "", getenv("FT_THEME") ? getenv("FT_THEME") : ""); dump(p);
    printf("%s\n", p);
    return 0;
}
