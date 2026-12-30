/*
 * app_state.c — portable application logic shared by the ESP32 firmware and
 * the SDL2 simulator. Extracted from main.c: radar settings/units persistence,
 * the selected-aircraft info panel, the UI coordinate refresh, the fetch
 * bounding-box math, and the shared LVGL timer callbacks + data-age display.
 *
 * No ESP-IDF APIs here — everything hardware/OS-specific goes through
 * platform.h, so this file compiles unchanged on both targets.
 */
#include "main.h"
#include "radar.h"
#include "opensky_client.h"
#include "flight_info.h"
#include "timezone.h"
#include "ui.h"
#include "ui_style.h"

extern lv_obj_t * ui_LabelCraftDist;
extern lv_obj_t * ui_LabelCraftBearing;
extern lv_obj_t * ui_LabelCraftRoute;
extern lv_obj_t * ui_LabelCraftCities;
#include "platform.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdbool.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define RADAR_NAMESPACE "radar"

#define REFRESH_DEFAULT_S 22
#define REFRESH_MIN_S     5

static float radarLat = 50.881130f;
static float radarLon = -1.265500f;
static float radarRangeKm = 50.0f;

/* OpenSky fetch interval, seconds. Persisted under radar:refresh.
   Clamped to [REFRESH_MIN_S, +inf) on set; default REFRESH_DEFAULT_S. */
static int refreshIntervalS = REFRESH_DEFAULT_S;

static bool gUnitsImperial = true;  /* true = ft + mph, false = m + km/h */

static uint32_t lastApiUpdateMs = 0;

static const char *GetCategoryName(int category)
{
    switch (category) {
    case 2:  return "Light";
    case 3:  return "Small";
    case 4:  return "Large";
    case 5:  return "Heavy Vortex";
    case 6:  return "Heavy";
    case 8:  return "Rotorcraft";
    case 9:  return "Glider";
    case 14: return "UAV";
    default: return "Unknown";
    }
}

/* Type and route lines. The type line shows the country of registration until
   (or unless) the aircraft type is known. */
static void UpdateFlightInfoUI(const Aircraft *a)
{
    if (!ui_LabelCraftRoute || !ui_LabelCraftCities) return;

    const FlightInfo *fi = NULL;
    FlightInfoState st = FlightInfo_Get(a, &fi);

    const char *country = a->originCountry[0] ? a->originCountry : "Unknown";
    lv_label_set_text(uic_LabelCraftOrigin, (fi && fi->type[0]) ? fi->type : country);

    char codes[32] = "--", cities[80];
    if (fi && fi->hasRoute) {
        snprintf(codes, sizeof(codes), "%s  " LV_SYMBOL_RIGHT "  %s", fi->fromCode, fi->toCode);
        snprintf(cities, sizeof(cities), "%s to %s", fi->fromCity, fi->toCity);
    } else {
        snprintf(cities, sizeof(cities), "%s",
                 st == FLIGHT_INFO_PENDING ? "Looking up route..." :
                 st == FLIGHT_INFO_FAILED  ? "Route lookup failed" : "Route unknown");
    }
    /* unchanged text is not re-set: that would restart the scroll animation */
    if (strcmp(lv_label_get_text(ui_LabelCraftRoute), codes) != 0)
        lv_label_set_text(ui_LabelCraftRoute, codes);
    if (strcmp(lv_label_get_text(ui_LabelCraftCities), cities) != 0)
        lv_label_set_text(ui_LabelCraftCities, cities);
}

void UpdateSelectedAircraftUI(void)
{
    Aircraft *a = Radar_GetSelectedAircraft();

    lv_label_set_text_fmt(uic_LabelPlaneCount, "%d aircraft in range", Radar_CountInRange());

    if (!a) {
        /* No aircraft selected: neutral placeholders (not design-time stubs). */
        lv_label_set_text(uic_LabelCraftName, "--");
        lv_obj_set_style_text_color(uic_LabelCraftName, lv_color_hex(UI_C_TEXT_3), 0);
        lv_label_set_text(uic_LabelCraftSpeed, "--");
        lv_label_set_text(uic_LabelCraftAlt, "--");
        lv_label_set_text(uic_LabelCraftHeading, "--");
        if (uic_LabelCraftClimb) {
            lv_label_set_text(uic_LabelCraftClimb, "--");
            lv_obj_set_style_text_color(uic_LabelCraftClimb, lv_color_hex(UI_C_TEXT), 0);
        }
        if (ui_LabelCraftDist)    lv_label_set_text(ui_LabelCraftDist, "--");
        if (ui_LabelCraftBearing) lv_label_set_text(ui_LabelCraftBearing, "--");
        lv_label_set_text(uic_LabelCraftOrigin,
                          Radar_CountInRange() ? "Tap an aircraft" : "No aircraft in range");
        if (ui_LabelCraftRoute)  lv_label_set_text(ui_LabelCraftRoute, "--");
        if (ui_LabelCraftCities) lv_label_set_text(ui_LabelCraftCities, "");
        return;
    }

    lv_obj_set_style_text_color(uic_LabelCraftName, lv_color_hex(UI_C_SELECT), 0);
    lv_label_set_text(
        uic_LabelCraftName,
        (a->callsign[0] != '\0') ? a->callsign : a->icao24);

    UpdateFlightInfoUI(a);

    char buf[64];

    if (a->onGround) {
        lv_label_set_text(uic_LabelCraftSpeed, "GND");
        lv_label_set_text(uic_LabelCraftAlt, "GND");
        if (uic_LabelCraftClimb)
        {
            lv_label_set_text(uic_LabelCraftClimb, "On ground");
            lv_obj_set_style_text_color(uic_LabelCraftClimb, lv_color_hex(UI_C_GROUND), 0);
        }
    } else {
        if (gUnitsImperial)
            snprintf(buf, sizeof(buf), "%.0f mph", a->velocity * 2.23694f);
        else
            snprintf(buf, sizeof(buf), "%.0f km/h", a->velocity * 3.6f);
        lv_label_set_text(uic_LabelCraftSpeed, buf);

        if (gUnitsImperial)
            snprintf(buf, sizeof(buf), "%.0f ft", a->predictedAltitude * 3.28084f);
        else
            snprintf(buf, sizeof(buf), "%.0f m", a->predictedAltitude);
        lv_label_set_text(uic_LabelCraftAlt, buf);

        if (uic_LabelCraftClimb) {
            uint32_t vc = UI_C_TEXT;
            if (fabsf(a->verticalRate) < 0.5f) {
                lv_label_set_text(uic_LabelCraftClimb, "Level");
            } else {
                vc = a->verticalRate > 0 ? UI_C_CLIMB : UI_C_DESCEND;
                if (gUnitsImperial)
                    snprintf(buf, sizeof(buf), "%+.0f fpm", a->verticalRate * 196.850f);
                else
                    snprintf(buf, sizeof(buf), "%+.1f m/s", a->verticalRate);
                lv_label_set_text(uic_LabelCraftClimb, buf);
            }
            lv_obj_set_style_text_color(uic_LabelCraftClimb, lv_color_hex(vc), 0);
        }
    }

    /* distance + bearing from the receiver (great-circle) */
    {
        const float D2R = 0.0174532925f;
        float lat1 = GetRadarLat() * D2R, lon1 = GetRadarLon() * D2R;
        float lat2 = a->latitude * D2R,   lon2 = a->longitude * D2R;
        float dlat = lat2 - lat1, dlon = lon2 - lon1;
        float h = sinf(dlat / 2) * sinf(dlat / 2) +
                  cosf(lat1) * cosf(lat2) * sinf(dlon / 2) * sinf(dlon / 2);
        float km = 2.0f * 6371.0f * atan2f(sqrtf(h), sqrtf(1.0f - h));
        float brg = atan2f(sinf(dlon) * cosf(lat2),
                           cosf(lat1) * sinf(lat2) - sinf(lat1) * cosf(lat2) * cosf(dlon)) / D2R;
        if (brg < 0) brg += 360.0f;
        if (ui_LabelCraftDist) {
            if (gUnitsImperial) snprintf(buf, sizeof(buf), "%.1f mi", km * 0.621371f);
            else                snprintf(buf, sizeof(buf), "%.1f km", km);
            lv_label_set_text(ui_LabelCraftDist, buf);
        }
        if (ui_LabelCraftBearing) {
            snprintf(buf, sizeof(buf), "%03.0f°", brg);
            lv_label_set_text(ui_LabelCraftBearing, buf);
        }
    }

    snprintf(buf, sizeof(buf), "%03.0f°", a->heading);
    lv_label_set_text(uic_LabelCraftHeading, buf);

    lv_label_set_text(uic_LabelCraftCategory, GetCategoryName(a->category));
}

void setUICoords(void)
{
    if (platform_lvgl_lock(-1)) {
        UpdateSelectedAircraftUI();

        char buf[64];
        snprintf(buf, sizeof(buf), "%.4f, %.4f", (double)radarLat, (double)radarLon);
        lv_label_set_text(uic_LabelCoords, buf);

        /* radar-panel loc readout (main screen) — snprintf, not
           lv_label_set_text_fmt: LVGL's printf has no %f support */
        if (ui_RadarLoc) {
            snprintf(buf, sizeof(buf), "%.4f, %.4f",
                     (double)radarLat, (double)radarLon);
            lv_label_set_text(ui_RadarLoc, buf);
        }

        if (uic_LabelRange)
            lv_label_set_text_fmt(uic_LabelRange, "%d km", (int)radarRangeKm);

        /* keep the units switch knob in sync with the stored value */
        if (uic_SwitchUnits) {
            if (gUnitsImperial)
                lv_obj_add_state(uic_SwitchUnits, LV_STATE_CHECKED);
            else
                lv_obj_clear_state(uic_SwitchUnits, LV_STATE_CHECKED);
        }

        platform_lvgl_unlock();
    }
}

void SaveRadarSettings(float lat, float lon, float rangeKm)
{
    platform_storage_set_blob(RADAR_NAMESPACE, "lat", &lat, sizeof(lat));
    platform_storage_set_blob(RADAR_NAMESPACE, "lon", &lon, sizeof(lon));
    platform_storage_set_blob(RADAR_NAMESPACE, "range", &rangeKm, sizeof(rangeKm));
    platform_log(PLAT_LOG_WARN, "RADAR", "Saved %.4f %.4f %.1f", lat, lon, rangeKm);
}

bool LoadRadarSettings(float *lat, float *lon, float *rangeKm)
{
    size_t len = sizeof(float);
    bool a = platform_storage_get_blob(RADAR_NAMESPACE, "lat", lat, &len);
    len = sizeof(float);
    bool b = platform_storage_get_blob(RADAR_NAMESPACE, "lon", lon, &len);
    len = sizeof(float);
    bool c = platform_storage_get_blob(RADAR_NAMESPACE, "range", rangeKm, &len);
    if (a && b && c)
        platform_log(PLAT_LOG_WARN, "RADAR",
                     "Loaded %.4f %.4f %.1f", *lat, *lon, *rangeKm);
    return a && b && c;
}

float GetRadarLat(void)   { return radarLat; }
float GetRadarLon(void)   { return radarLon; }
float GetRadarRange(void) { return radarRangeKm; }

void SetRadarSettings(float lat, float lon, float rangeKm)
{
    radarLat = lat;
    radarLon = lon;
    radarRangeKm = rangeKm;
    SaveRadarSettings(radarLat, radarLon, radarRangeKm);
    Radar_SetCenter(radarLat, radarLon, radarRangeKm);
    TimeZone_Update(radarLat, radarLon);
    ui_Screen3_refresh_clock();
    setUICoords();
}

void SetRadarRange(float rangeKm)
{
    if (rangeKm < 10.0f) rangeKm = 10.0f;
    if (rangeKm > 500.0f) rangeKm = 500.0f;
    radarRangeKm = rangeKm;
    SaveRadarSettings(radarLat, radarLon, radarRangeKm);
    Radar_SetCenter(radarLat, radarLon, radarRangeKm);
    setUICoords();
    Radar_Refresh();
}

bool GetUnitsImperial(void) { return gUnitsImperial; }

/* ---- refresh interval (seconds) ---- */
int GetRefreshInterval(void) { return refreshIntervalS; }

void SetRefreshInterval(int seconds)
{
    if (seconds < REFRESH_MIN_S) seconds = REFRESH_MIN_S;
    refreshIntervalS = seconds;
    platform_storage_set_i32(RADAR_NAMESPACE, "refresh", refreshIntervalS);
}

bool LoadRefreshInterval(void)
{
    int32_t v = REFRESH_DEFAULT_S;
    if (platform_storage_get_i32(RADAR_NAMESPACE, "refresh", &v))
        refreshIntervalS = (v < REFRESH_MIN_S) ? REFRESH_MIN_S : (int)v;
    else
        refreshIntervalS = REFRESH_DEFAULT_S;
    return true;
}

void SaveUnits(void)
{
    platform_storage_set_u8(RADAR_NAMESPACE, "units", gUnitsImperial ? 1 : 0);
}

void LoadUnits(void)
{
    uint8_t v = 1;
    if (platform_storage_get_u8(RADAR_NAMESPACE, "units", &v))
        gUnitsImperial = (v != 0);
    else
        gUnitsImperial = true;
}

void SetUnits(bool imperial)
{
    gUnitsImperial = imperial;
    SaveUnits();

    if (uic_SwitchUnits) {
        if (gUnitsImperial)
            lv_obj_add_state(uic_SwitchUnits, LV_STATE_CHECKED);
        else
            lv_obj_clear_state(uic_SwitchUnits, LV_STATE_CHECKED);
    }

    UpdateSelectedAircraftUI();
    Radar_Refresh();
}

void LoadTrail(void)
{
    uint8_t v = 0;
    if (platform_storage_get_u8(RADAR_NAMESPACE, "trail", &v))
        Radar_SetTrail(v != 0);
    else
        Radar_SetTrail(false);

    /* Always force the trail OFF on boot, regardless of the NVS-stored
       value. The user reported the trail was "still showing on main
       GUI" even after toggling it off — root cause was a stale NVS
       value from a previous session that kept coming back. Reset to
       OFF here and persist the cleared value so subsequent boots
       start cleanly. The user can re-enable via the toggle if they
       want it on. */
    Radar_SetTrail(false);
    platform_storage_set_u8("radar", "trail", 0);

    if (uic_SwitchTrail) {
        if (showSelectedTrail)
            lv_obj_add_state(uic_SwitchTrail, LV_STATE_CHECKED);
        else
            lv_obj_clear_state(uic_SwitchTrail, LV_STATE_CHECKED);
    }

    /* Sync the right-rail trail switch on Screen1 to the same state. */
    syncTrailSwitchState();
}

/* Fetch bounding box for a center + radius (km). */
void ComputeBBox(float centerLat, float centerLon, float radiusKm,
                 float *minLat, float *maxLat, float *minLon, float *maxLon)
{
    float latDelta = radiusKm / 111.0f;
    float lonDelta = radiusKm / (111.0f * cosf(centerLat * (float)M_PI / 180.0f));
    *minLat = centerLat - latDelta;
    *maxLat = centerLat + latDelta;
    *minLon = centerLon - lonDelta;
    *maxLon = centerLon + lonDelta;
}

/* Called right after a successful OpenSky fetch+parse so data-age is measured
   from the refresh, not from boot. */
void AppState_RecordApiUpdate(void)
{
    lastApiUpdateMs = platform_now_ms();
}

uint32_t AppState_GetApiAgeSec(void)
{
    if (lastApiUpdateMs == 0) return 9999;
    return (platform_now_ms() - lastApiUpdateMs) / 1000;
}

/* Refresh the bottom-of-radar API-age label and turn it red when the
   data is stale (>60s). */
void AppState_UpdateAgeLabel(void)
{
    uint32_t age = AppState_GetApiAgeSec();

    extern lv_obj_t * ui_LabelAPIRefreshBig;
    if (ui_LabelAPIRefreshBig) {
        if (age >= 9999) {
            lv_label_set_text(ui_LabelAPIRefreshBig, "Waiting for data");
            lv_obj_set_style_text_color(ui_LabelAPIRefreshBig, lv_color_hex(UI_C_TEXT_3), LV_PART_MAIN);
            return;
        }
        else lv_label_set_text_fmt(ui_LabelAPIRefreshBig, "Updated %us ago", (unsigned)age);
        lv_color_t c = (age > 60) ? lv_color_hex(UI_C_ERR)
                                  : lv_color_hex(UI_C_OK);
        lv_obj_set_style_text_color(ui_LabelAPIRefreshBig, c, LV_PART_MAIN);
    }
}

/* Show the centred "Waiting for OpenSky API..." banner on the radar panel.
   Called once at boot — see AppState_HideWaitingBanner() for the off-switch. */
void AppState_ShowWaitingBanner(void)
{
    extern lv_obj_t * ui_LabelWaitingBanner;
    if (ui_LabelWaitingBanner)
        lv_obj_clear_flag(ui_LabelWaitingBanner, LV_OBJ_FLAG_HIDDEN);
}

/* Show the banner with a reason, after a failed fetch. LVGL lock held. */
void AppState_ShowFetchError(const char *text)
{
    extern lv_obj_t * ui_LabelWaitingBanner;
    if (!ui_LabelWaitingBanner || !text[0]) return;
    lv_label_set_text_fmt(ui_LabelWaitingBanner, LV_SYMBOL_WARNING "  %s", text);
    lv_obj_clear_flag(ui_LabelWaitingBanner, LV_OBJ_FLAG_HIDDEN);
}

/* Hide the banner. Called after every successful OpenSky fetch. */
void AppState_HideWaitingBanner(void)
{
    extern lv_obj_t * ui_LabelWaitingBanner;
    if (ui_LabelWaitingBanner)
        lv_obj_add_flag(ui_LabelWaitingBanner, LV_OBJ_FLAG_HIDDEN);
}

/* ---- shared LVGL timer callbacks (used by both targets) ---- */

void AppState_SweepTimerCb(lv_timer_t *t)
{
    (void)t;
    Radar_SweepTick();
}

void AppState_AircraftUiTimerCb(lv_timer_t *t)
{
    (void)t;
    /* Runs in the LVGL task, so it is the reliable place to re-match the
       selection after the fetch task rebuilt gAircraft[] (the fetch task's
       own reconcile can miss its lock) and to auto-pick when empty. */
    Radar_ReconcileSelection();
    UpdateSelectedAircraftUI();
    AppState_UpdateAgeLabel();

    /* clock in the status bar */
    if (uic_LabelClock) {
        char tm[8];
        platform_localtime_hm(tm, sizeof(tm));
        lv_label_set_text(uic_LabelClock, tm);
        if (ui_LabelClockUtc) {
            if (TimeZone_IsUtc()) {
                lv_obj_clear_flag(ui_LabelClockUtc, LV_OBJ_FLAG_HIDDEN);
                lv_obj_align_to(ui_LabelClockUtc, uic_LabelClock, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -5);
            } else {
                lv_obj_add_flag(ui_LabelClockUtc, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
}

/* ---------------- LCD pixel clock ---------------- */

/* Elecrow's factory firmware for board V1.3-V1.5 uses 21 MHz, and its ESPHome
   example 20. 20 divides the 160 MHz source exactly, so the clock itself is
   steady; 16 was visibly unstable on one of two boards. */
#define LCD_CLOCK_DEFAULT 20
#define LCD_CLOCK_MIN     12
#define LCD_CLOCK_MAX     22      /* limit for 80 MHz octal PSRAM */

static int lcdClockMhz = LCD_CLOCK_DEFAULT;

int GetLcdClock(void) { return lcdClockMhz; }

void SetLcdClock(int mhz)
{
    if (mhz < LCD_CLOCK_MIN) mhz = LCD_CLOCK_MIN;
    if (mhz > LCD_CLOCK_MAX) mhz = LCD_CLOCK_MAX;
    if (mhz == lcdClockMhz) return;
    lcdClockMhz = mhz;
    platform_set_lcd_clock(mhz);
    platform_storage_set_i32("lcd", "pclk", mhz);
}

void LoadLcdClock(void)
{
    int32_t v;
    if (platform_storage_get_i32("lcd", "pclk", &v) &&
        v >= LCD_CLOCK_MIN && v <= LCD_CLOCK_MAX && v != lcdClockMhz) {
        lcdClockMhz = (int)v;
        platform_set_lcd_clock(lcdClockMhz);
    }
    ui_Screen3_refresh_lcd_clock();
}
