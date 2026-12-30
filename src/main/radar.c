#include "radar.h"
#include "main.h"
#include "platform.h"
#include "ui.h"   /* LV_IMG_DECLARE(ui_img_aircraft_*_png) */
#include "ui_style.h"
#include "airports.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static lv_obj_t *radarObject = NULL;

static float radarCenterLat = 12.9716f;
static float radarCenterLon = 77.5946f;
static float radarRadiusKm = 50.0f;

static float sweepAngle = 0.0f;

bool showAircraftLabels = true;

/* Selected-aircraft trail: one ring buffer for whichever aircraft is
   selected, so it survives the 22s OpenSky refresh (which rebuilds the
   gAircraft array) and resets only when the selection changes. */
bool showSelectedTrail = false;

#define TRAIL_MAX 64
static float trailLat[TRAIL_MAX];
static float trailLon[TRAIL_MAX];
static int    trailHead  = 0;   /* next write index */
static int    trailCount = 0;
static uint32_t trailLastMs = 0;
static char   trailIcao[16] = "";

char selectedIcao24[16] = "";

int selectedAircraft = -1;

void Radar_ClearTrail(void)
{
    trailHead  = 0;
    trailCount = 0;
    trailLastMs = 0;
    trailIcao[0] = '\0';
}

void Radar_SetTrail(bool on)
{
    showSelectedTrail = on;
    /* Always start with an empty trail so the toggle has a clear visual
       effect: switching ON does not inherit stale positions from a previous
       selection, and switching OFF clears the buffer immediately. */
    Radar_ClearTrail();
}

/* True when the aircraft lies inside the range ring (i.e. is drawn). */
static bool InRange(const Aircraft *a)
{
    float kLon = cosf(radarCenterLat * 3.14159265f / 180.0f);
    float dLat = a->predictedLat - radarCenterLat;
    float dLon = (a->predictedLon - radarCenterLon) * kLon;
    return (dLat * dLat + dLon * dLon) * (111.32f * 111.32f) <= radarRadiusKm * radarRadiusKm;
}

/* Number of valid aircraft inside the range ring (what the scope shows). */
int Radar_CountInRange(void)
{
    int n = 0;
    for (int i = 0; i < gAircraftCount; i++)
        if (gAircraft[i].valid && InRange(&gAircraft[i])) n++;
    return n;
}

/* Select the aircraft nearest the receiver, preferring airborne ones
   (a parked aircraft is a dull default). Clears the selection if there
   is nothing valid to pick. */
void Radar_AutoSelect(void)
{
    int best = -1;
    float bestD2 = 1.0e30f;
    float kLon = cosf(radarCenterLat * 3.14159265f / 180.0f);
    for (int pass = 0; pass < 2 && best < 0; pass++)       /* pass 0: airborne only */
    {
        for (int i = 0; i < gAircraftCount; i++)
        {
            const Aircraft *a = &gAircraft[i];
            if (!a->valid) continue;
            if (pass == 0 && a->onGround) continue;
            float dLat = a->predictedLat - radarCenterLat;   /* equirectangular: fine at radar ranges */
            float dLon = (a->predictedLon - radarCenterLon) * kLon;
            float d2 = dLat * dLat + dLon * dLon;
            /* only aircraft actually drawn on the scope: OpenSky's query box is
               square, so its corners return aircraft beyond the range ring */
            if (!InRange(a)) continue;
            if (d2 < bestD2) { bestD2 = d2; best = i; }
        }
    }
    if (best < 0)
    {
        selectedAircraft = -1;
        selectedIcao24[0] = '\0';
        return;
    }
    selectedAircraft = best;
    strncpy(selectedIcao24, gAircraft[best].icao24, sizeof(selectedIcao24) - 1);
    selectedIcao24[sizeof(selectedIcao24) - 1] = '\0';
}

void Radar_ReconcileSelection(void)
{
    if (gAircraftCount <= 0)
    {
        selectedAircraft = -1;
        selectedIcao24[0] = '\0';
        return;
    }

    // Nothing selected (first load, or the previous pick left the area):
    // auto-select so the info panel always shows something.
    if (selectedIcao24[0] == '\0')
    {
        Radar_AutoSelect();
        return;
    }

    // Try to find previously selected aircraft (exact string match).
    // ICAO hex is 6 chars and OpenSky always returns lowercase, but use
    // strncmp against the stored length to avoid any trailing-NUL hazards
    // if upstream parsing ever returns an unpadded buffer.
    size_t wantLen = strnlen(selectedIcao24, sizeof(selectedIcao24));
    for (int i = 0; i < gAircraftCount; i++)
    {
        const char *got = gAircraft[i].icao24;
        size_t gotLen = strnlen(got, sizeof(gAircraft[i].icao24));
        if (gotLen == wantLen && memcmp(got, selectedIcao24, wantLen) == 0)
        {
            if (!InRange(&gAircraft[i]))
                break;                      /* flew off the scope: pick another */
            selectedAircraft = i;
            return;
        }
    }

    // Previously selected aircraft disappeared (out of radar range, or the
    // OpenSky response omitted it this cycle): pick the nearest one instead
    // of leaving the info panel blank.
    Radar_AutoSelect();
}

Aircraft *Radar_GetSelectedAircraft(void)
{
    if (selectedAircraft < 0 ||
        selectedAircraft >= gAircraftCount)
    {
        return NULL;
    }

    return &gAircraft[selectedAircraft];
}

void Radar_PredictAircraft(void)
{
    for (int i = 0;
         i < gAircraftCount;
         i++)
    {
        Aircraft *a =
            &gAircraft[i];

        if (!a->valid)
            continue;

        uint32_t now =
            platform_now_ms();

        float dt =
            (now - a->lastUpdateMs) /
            1000.0f;

        a->lastUpdateMs = now;

        /* Integrate vertical rate (m/s) into predicted altitude so the
           displayed altitude climbs/descends smoothly between OpenSky
           fetches, matching the climb indicator. Reset to the fetched
           altitude on each parse. */
        if (!a->onGround)
        {
            a->predictedAltitude +=
                a->verticalRate * dt;
        }

        float speedKmh =
            a->velocity * 3.6f;

        float distanceKm =
            speedKmh * dt / 3600.0f;

        float headingRad =
            a->heading *
            0.0174532925f;

        float northKm =
            cosf(headingRad) *
            distanceKm;

        float eastKm =
            sinf(headingRad) *
            distanceKm;

        a->predictedLat +=
            northKm / 111.0f;

        float lonScale =
            111.0f *
            cosf(
                a->predictedLat *
                0.0174532925f);

        if (lonScale > 0.001f)
        {
            a->predictedLon +=
                eastKm / lonScale;
        }
    }

    /* Record a trail point for the selected aircraft (throttled to ~1s so the
       64-point buffer covers ~1 minute of flight). Reset when the selection
       changes so the trail always belongs to the currently-selected craft. */
    if (showSelectedTrail && selectedAircraft >= 0 &&
        selectedAircraft < gAircraftCount)
    {
        Aircraft *sel = &gAircraft[selectedAircraft];

        if (strcmp(trailIcao, sel->icao24) != 0)
        {
            strncpy(trailIcao, sel->icao24, sizeof(trailIcao) - 1);
            trailIcao[sizeof(trailIcao) - 1] = '\0';
            trailHead  = 0;
            trailCount = 0;
        }

        uint32_t now = platform_now_ms();
        if (trailLastMs == 0 || (now - trailLastMs) >= 1000)
        {
            trailLat[trailHead] = sel->predictedLat;
            trailLon[trailHead] = sel->predictedLon;
            trailHead = (trailHead + 1) % TRAIL_MAX;
            if (trailCount < TRAIL_MAX) trailCount++;
            trailLastMs = now;
        }
    }
}

/* Sweep geometry, shared by the draw callback and the invalidation below. */
#define SWEEP_STEP_DEG   3.0f
#define GLOW_LINES       12
#define GLOW_STEP_DEG    2.5f

static void AreaGrow(lv_area_t *r, int px, int py)
{
    if (px < r->x1) r->x1 = px;
    if (px > r->x2) r->x2 = px;
    if (py < r->y1) r->y1 = py;
    if (py > r->y2) r->y2 = py;
}

/* Grow `r` to cover the pie wedge [a0, a1] (math degrees, CCW, a1 > a0)
   centred on (cx, cy) with radius `rad` (screen y grows downward). */
static void WedgeBounds(int cx, int cy, int rad, float a0, float a1, lv_area_t *r)
{
    AreaGrow(r, cx, cy);
    for (float a = a0; ; a += 5.0f)                 /* sample the arc every 5 deg */
    {
        if (a > a1) a = a1;
        float t = a * 0.0174532925f;
        AreaGrow(r, cx + (int)(cosf(t) * rad), cy - (int)(sinf(t) * rad));
        if (a >= a1) break;
    }
}

void Radar_SweepTick(void)
{
    float prev = sweepAngle;
    sweepAngle -= SWEEP_STEP_DEG;
    if (sweepAngle < 0.0f) sweepAngle += 360.0f;

    if (!radarObject) return;

    /* Only redraw the wedge the sweep + afterglow moved through, not the
       whole 460x460 scope: the old full invalidation every 30 ms held the
       ESP32 at ~9 FPS / 92% CPU. */
    lv_area_t c;
    lv_obj_get_content_coords(radarObject, &c);
    int w = c.x2 - c.x1, h = c.y2 - c.y1;
    int cx = c.x1 + w / 2, cy = c.y1 + h / 2, rad = LV_MIN(w, h) / 2;

    if (prev < sweepAngle) prev += 360.0f;                     /* wrapped past 0    */
    float a0 = sweepAngle;                                     /* new leading arm   */
    float a1 = prev + (GLOW_LINES - 1) * GLOW_STEP_DEG;        /* old tail of glow  */
    lv_area_t r = { cx, cy, cx, cy };
    if (a1 < 360.0f) {
        WedgeBounds(cx, cy, rad, a0, a1, &r);
    } else if (a0 >= 360.0f - 0.01f) {
        WedgeBounds(cx, cy, rad, a0 - 360.0f, a1 - 360.0f, &r);
    } else {                                                   /* crosses 0 deg     */
        WedgeBounds(cx, cy, rad, a0, 360.0f, &r);
        WedgeBounds(cx, cy, rad, 0.0f, a1 - 360.0f, &r);
    }
    r.x1 -= 3; r.y1 -= 3; r.x2 += 3; r.y2 += 3;               /* AA + line width   */
    lv_obj_invalidate_area(radarObject, &r);
}

static bool LatLonToRadar(
    float lat,
    float lon,
    int radiusPixels,
    int *x,
    int *y,
    float *outDistKm)
{
    float dx = lon - radarCenterLon;
    float dy = lat  - radarCenterLat;

    float kmPerDegLat = 111.0f;
    float kmPerDegLon = 111.0f *
        cosf(radarCenterLat * 3.14159265f / 180.0f);

    float eastKm  = dx * kmPerDegLon;
    float northKm = dy * kmPerDegLat;

    float distance = sqrtf(eastKm * eastKm + northKm * northKm);

    if (outDistKm) *outDistKm = distance;

    if (distance > radarRadiusKm)
        return false;

    *x = (int)((eastKm  / radarRadiusKm) * radiusPixels);
    *y = (int)((-northKm / radarRadiusKm) * radiusPixels);

    return true;
}

static bool AircraftToRadar(
    Aircraft *a,
    int radiusPixels,
    int *x,
    int *y)
{
    return LatLonToRadar(a->predictedLat, a->predictedLon,
                         radiusPixels, x, y, NULL);
}

/* Three size classes with three different glyph shapes (tiny plane,
   medium plane silhouette, big plane silhouette). The class is driven
   EXCLUSIVELY by the OpenSky `category` field when it carries real
   data. When OpenSky returns no category (which is the case for the
   vast majority of real traffic), the aircraft is MEDIUM.

   We deliberately do NOT fall back to barometric altitude to classify
   aircraft, because altitude is unreliable as a size proxy:
     - Narrow-bodies (B737, A320) and wide-bodies (B777, A380) cruise
       at overlapping altitudes (FL300-410). A B737 at FL350 cannot be
       told apart from a B777 at FL350 by altitude alone.
     - Regional jets and turboprops cruise far lower than airliners
       (3,000-7,000 m vs 9,000-12,000 m), so an altitude-based scheme
       would mis-classify a regional jet at FL100 as "light aircraft".
     - The OpenSky barometric altitude field is itself sometimes null,
       which would mean a real airliner suddenly drops to a tiny icon.

   Two identical aircraft types with the same OpenSky data will now
   always classify the same way. Aircraft without category data default
   to MEDIUM so they remain visible rather than collapsing to a dot.

   OpenSky category reference (states-array index 17):
     0  No information at all
     1  No ADS-B Emitter Category Information
     2  Light (< 15500 lbs)                           -> SMALL
     3  Small (15500 to 75000 lbs)                    -> MEDIUM
     4  Large (75000 to 300000 lbs)                   -> MEDIUM
     5  High Vortex Large (e.g. B-757)                -> LARGE
     6  Heavy (> 300000 lbs) — wide-bodies           -> LARGE
     7  High Performance (> 5g, > 400 kts)            -> MEDIUM
     8  Rotorcraft                                    -> SMALL
     9  Glider / sailplane                            -> SMALL
    10  Lighter-than-air                              -> SMALL
    11  Parachutist / Skydiver                        -> SMALL
    12  Ultralight / hang-glider / paraglider         -> SMALL
    13  Reserved                                      -> MEDIUM
    14  Unmanned Aerial Vehicle                       -> SMALL
    15  Space / Trans-atmospheric vehicle             -> SMALL
    16-20  Surface vehicles + obstacles               -> MEDIUM */
typedef enum
{
    AC_SMALL  = 0,   /* tiny plane silhouette — light aircraft, glider, UAV, etc. */
    AC_HELI   = 1,   /* helicopter silhouette — OpenSky category 8 only */
    AC_MEDIUM = 2,   /* standard plane silhouette — narrow-body jets */
    AC_LARGE  = 3,   /* big plane silhouette — wide-body jets */
} AircraftClass;

/* Callsign-prefix lookup. OpenSky rarely populates the category field,
   so for many aircraft we have no way to know if they're a helicopter
   or a wide-body unless we recognise the callsign. This table is a
   small subset of well-known operators whose aircraft type is
   essentially fixed by their callsign prefix.

   The prefix is matched case-insensitively against the first N
   characters of `callsign`. Trimmed callsigns are used because OpenSky
   sometimes pads with trailing spaces.

   Entries are deliberately conservative — only operators whose fleet
   is overwhelmingly one type get a fixed mapping. Mixed-fleet
   operators (e.g. Jet Airways, which flew both narrow-bodies and
   wide-bodies) are intentionally omitted. */
static int CallsignClassOrUnset(const Aircraft *a)
{
    const char *cs = a->callsign;

    /* Helicopter operators. Pawan Hans (PN / PNTHR) is overwhelmingly
       rotorcraft in Indian airspace. UK Police, Irish Coast Guard,
       and German ADAC are all helicopter fleets. */
    if (strncmp(cs, "PNTHR", 5) == 0) return AC_HELI;
    if (strncmp(cs, "PN",    2) == 0) return AC_HELI;
    if (strncmp(cs, "HLE",   3) == 0) return AC_HELI;   /* e.g. HLE01 */
    if (strncmp(cs, "G-POL", 5) == 0) return AC_HELI;   /* UK police */
    if (strncmp(cs, "IRGC",  4) == 0) return AC_HELI;   /* Irish coast guard */

    /* Wide-body operators. Emirates, Singapore, Cathay, Qatar, Etihad,
       Qantas, Lufthansa's LH long-haul, ANA, JAL — essentially always
       operate wide-body aircraft. */
    if (strncmp(cs, "UAE", 3) == 0) return AC_LARGE;
    if (strncmp(cs, "SIA", 3) == 0) return AC_LARGE;
    if (strncmp(cs, "CPA", 3) == 0) return AC_LARGE;
    if (strncmp(cs, "QTR", 3) == 0) return AC_LARGE;
    if (strncmp(cs, "ETD", 3) == 0) return AC_LARGE;
    if (strncmp(cs, "QFA", 3) == 0) return AC_LARGE;
    if (strncmp(cs, "ANA", 3) == 0) return AC_LARGE;
    if (strncmp(cs, "JAL", 3) == 0) return AC_LARGE;

    return -1;
}

static AircraftClass ClassifyAircraft(const Aircraft *a)
{
    /* 1. Callsign-prefix lookup first — most reliable for known
          operators (helicopter fleets, wide-body airlines). */
    int cs = CallsignClassOrUnset(a);
    if (cs >= 0)
    {
        return (AircraftClass)cs;
    }

    /* 2. OpenSky category, when populated. */
    if (!a->categoryKnown)
    {
        return AC_MEDIUM;
    }

    switch (a->category)
    {
    case 8:   /* Rotorcraft — gets its own helicopter silhouette so it's
                  clearly identifiable instead of looking like a tiny
                  plane. */
        return AC_HELI;

    case 2:   /* Light */
    case 9:   /* Glider */
    case 10:  /* Lighter-than-air */
    case 11:  /* Parachutist */
    case 12:  /* Ultralight */
    case 14:  /* UAV */
    case 15:  /* Space / trans-atmospheric */
        return AC_SMALL;

    case 5:   /* High Vortex Large (B-757) */
    case 6:   /* Heavy (B777, A380, B747) */
        return AC_LARGE;

    case 3:   /* Small */
    case 4:   /* Large (75k-300k lbs — narrow-body jets) */
    case 7:   /* High Performance */
    case 13:  /* Reserved */
    case 16:  /* Surface vehicle — emergency */
    case 17:  /* Surface vehicle — service */
    case 18:  /* Point obstacle */
    case 19:  /* Cluster obstacle */
    case 20:  /* Line obstacle */
        return AC_MEDIUM;

    /* OpenSky "no information" codes (0, 1) — treat as MEDIUM so an
       aircraft without category data stays visible. */
    case 0:
    case 1:
    default:
        return AC_MEDIUM;
    }
}

static lv_color_t ClimbColor(
    const Aircraft *a)
{
    /* Must match the legend in ui_Screen1.c */
    if (a->onGround)              return lv_color_hex(UI_C_GROUND);
    if (UI_ColourModeGet() == UI_COLOUR_ALTITUDE)
        return lv_color_hex(UI_AltitudeColour(a->predictedAltitude));
    if (a->verticalRate > 0.5f)   return lv_color_hex(UI_C_CLIMB);
    if (a->verticalRate < -0.5f)  return lv_color_hex(UI_C_DESCEND);
    return lv_color_hex(UI_C_LEVEL);
}

/* Rotate (px, py) by `heading_deg` (0 = up / north, clockwise positive)
   around the centre point (cx, cy), in screen space. Uses LVGL's
   trigonometry helpers so the math matches what the rest of LVGL does.
   The result is stored in `out_x` / `out_y`. */

/* Draw a top-down plane glyph at (cx, cy), rotated by `heading_deg`.
   Composed of three filled rectangles in `dsc`:
     - wings: horizontal bar centred on the aircraft, span = 2*wing_half_span
     - fuselage: vertical bar from -fuselage_length/2 to +fuselage_length/2
     - tail: small horizontal bar at the rear (back of the fuselage)
   All rectangles are drawn in their rotated positions so the whole
   aircraft points in the direction of `heading_deg`. */


static void DrawAircraft(
    lv_draw_ctx_t *draw_ctx,
    int x,
    int y,
    const Aircraft *a,
    bool selected)
{
    /* Three size classes — the simple coloured arrow used before the
       SVG-sprite iteration. A filled triangle (chevron) plus a small
       fuselage rectangle, rotated by heading. The colour comes from
       ClimbColor so climb state is shown by the arrow colour directly
       — no separate dot needed. The selected ring and the helicopter
       H-in-circle stay as before. */
    AircraftClass cls = ClassifyAircraft(a);
    lv_color_t color = ClimbColor(a);

    if (cls == AC_HELI)
    {
        /* Helicopter: H-in-circle (FAA/ICAO convention). Larger than
           the original (heliR 11) so it reads at the same visual
           weight as a medium-class aircraft — about 25% bigger than
           the light-aircraft icon. The "H" letter and font scale to
           match. */
        int heliR = 13;

        lv_draw_arc_dsc_t heli_ring;
        lv_draw_arc_dsc_init(&heli_ring);
        heli_ring.color = color;
        heli_ring.width = 2;
        lv_point_t heli_center = {.x = x, .y = y};
        lv_draw_arc(draw_ctx, &heli_ring, &heli_center, heliR, 0, 360);

        lv_draw_label_dsc_t hd;
        lv_draw_label_dsc_init(&hd);
        hd.color = color;
        hd.font  = &lv_font_montserrat_16;
        hd.align = LV_TEXT_ALIGN_CENTER;

        lv_area_t h_area = {
            .x1 = x - 9, .y1 = y - 11,
            .x2 = x + 9, .y2 = y + 11};
        lv_draw_label(draw_ctx, &hd, &h_area, "H", NULL);
    }
    else
    {
        /* Aircraft icon — top-down plane glyph. Three thin lines:
             - fuselage (along the heading axis)
             - wings (perpendicular through the centre)
             - tail bar (perpendicular at the tail end)

           Three size classes. Each step is +50% of the previous:
             - small  (light / UAV)            = baseline 8 px
             - medium (B737 / A320 narrow)     = +50% = 12 px
             - large  (wide-body / heavy)      = +50% = 18 px
           Selected aircraft get an extra +4 bump so the ring has
           a clear gap. */

        int size;
        switch (cls)
        {
        case AC_SMALL:  size = selected ? 10 : 7;  break;   /* light / UAV  */
        case AC_MEDIUM: size = selected ? 13 : 10; break;   /* narrow-body  */
        case AC_LARGE:  size = selected ? 17 : 14; break;   /* wide-body    */
        default:        size = selected ? 13 : 10; break;
        }

        float h = (float)a->heading * 0.0174532925f;
        float ch = cosf(h);
        float sh = sinf(h);
        float L = (float)size;                       /* nose-to-centre length */

        /* Unit-space jet silhouette (R = right, F = forward), built from three
           CONVEX parts because LVGL 8 only fills convex polygons. */
        static const float FUS[6][2]  = { {0, 1.00f}, {0.13f, 0.72f}, {0.11f, -0.78f},
                                          {0, -0.92f}, {-0.11f, -0.78f}, {-0.13f, 0.72f} };
        static const float WING[4][2] = { {0, 0.42f}, {0.98f, -0.18f}, {0.98f, -0.32f}, {-0.98f, -0.32f} };
        static const float WING2[3][2]= { {0, 0.42f}, {-0.98f, -0.18f}, {-0.98f, -0.32f} };
        static const float TAIL[3][2] = { {0, -0.52f}, {0.42f, -0.92f}, {-0.42f, -0.92f} };

        lv_draw_rect_dsc_t fill;
        lv_draw_rect_dsc_init(&fill);
        fill.bg_color = color;
        fill.bg_opa   = LV_OPA_COVER;

        /* fuselage needs >= ~2 px width to be visible at small sizes */
        float fw = (L * 0.13f < 1.6f) ? (1.6f / (L * 0.13f)) : 1.0f;

#define XF(R, F) (lv_coord_t)(x + lroundf(((R) * ch + (F) * sh) * L))
#define YF(R, F) (lv_coord_t)(y - lroundf(((F) * ch - (R) * sh) * L))
        lv_point_t p[6];
        for (int k = 0; k < 6; k++) { p[k].x = XF(FUS[k][0] * fw, FUS[k][1]); p[k].y = YF(FUS[k][0] * fw, FUS[k][1]); }
        lv_draw_polygon(draw_ctx, &fill, p, 6);
        for (int k = 0; k < 4; k++) { p[k].x = XF(WING[k][0], WING[k][1]);  p[k].y = YF(WING[k][0], WING[k][1]); }
        lv_draw_polygon(draw_ctx, &fill, p, 4);
        for (int k = 0; k < 3; k++) { p[k].x = XF(WING2[k][0], WING2[k][1]); p[k].y = YF(WING2[k][0], WING2[k][1]); }
        lv_draw_polygon(draw_ctx, &fill, p, 3);
        for (int k = 0; k < 3; k++) { p[k].x = XF(TAIL[k][0], TAIL[k][1]);  p[k].y = YF(TAIL[k][0], TAIL[k][1]); }
        lv_draw_polygon(draw_ctx, &fill, p, 3);
#undef XF
#undef YF
    }

    if (selected)
    {
        int ringRadius;
        switch (cls)
        {
        case AC_HELI:   ringRadius = 20; break;
        case AC_SMALL:  ringRadius = 15; break;   /* clears size 10 */
        case AC_MEDIUM: ringRadius = 18; break;   /* clears size 13 */
        case AC_LARGE:  ringRadius = 23; break;   /* clears size 17 */
        default:        ringRadius = 18; break;
        }

        lv_draw_arc_dsc_t ring;
        lv_draw_arc_dsc_init(&ring);
        ring.color = lv_color_hex(UI_C_SELECT);
        ring.width = 2;

        lv_point_t center = {.x = x, .y = y};
        lv_draw_arc(draw_ctx, &ring, &center, ringRadius, 0, 360);
    }
}

/* Draw a short text label centered on (px,py) in the given color/font. */
static void draw_centered_label(
    lv_draw_ctx_t *draw_ctx,
    int px, int py,
    const char *text,
    lv_color_t color,
    const lv_font_t *font)
{
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.color = color;
    d.font  = font;
    d.align = LV_TEXT_ALIGN_CENTER;

    lv_area_t a = {
        .x1 = px - 60, .y1 = py - 10,
        .x2 = px + 60, .y2 = py + 10};
    lv_draw_label(draw_ctx, &d, &a, text, NULL);
}

/* Bezel ticks, N/E/S/W, range labels, faint crosshair and centre mark. */
static void draw_compass_and_scale(
    lv_draw_ctx_t *draw_ctx,
    int cx, int cy, int radius)
{
    /* degree bezel: minor tick every 10 deg, major every 30 deg */
    lv_draw_line_dsc_t tick;
    lv_draw_line_dsc_init(&tick);
    tick.color = lv_color_hex(UI_C_SCOPE);
    for (int deg = 0; deg < 360; deg += 10)
    {
        bool major = (deg % 30) == 0;
        bool cardinal = (deg % 90) == 0;
        if (cardinal) continue;              /* letters go there */
        float rad = deg * 0.0174532925f;
        float sx = sinf(rad), sy = -cosf(rad);
        int r1 = radius - (major ? 10 : 5);
        tick.width = major ? 2 : 1;
        tick.opa   = major ? 220 : 120;
        lv_point_t p1 = {cx + (int)(sx * r1),     cy + (int)(sy * r1)};
        lv_point_t p2 = {cx + (int)(sx * radius), cy + (int)(sy * radius)};
        lv_draw_line(draw_ctx, &tick, &p1, &p2);
    }

    /* N/E/S/W just inside the rim */
    static const struct { const char *t; float deg; } card[4] = {
        {"N", 0.0f}, {"E", 90.0f}, {"S", 180.0f}, {"W", 270.0f},
    };
    int edge = radius - 14;
    for (int k = 0; k < 4; k++)
    {
        float rad = card[k].deg * 0.0174532925f;
        int px = cx + (int)(sinf(rad) * edge);
        int py = cy - (int)(cosf(rad) * edge);
        draw_centered_label(draw_ctx, px, py, card[k].t,
                            lv_color_hex(k == 0 ? UI_C_TEXT : UI_C_SCOPE_TEXT),
                            &lv_font_montserrat_14);
    }

    /* range labels on the 45 deg (NE) radial, just outside each ring */
    const float fracs[] = { 0.25f, 0.50f, 0.75f, 1.0f };
    char buf[16];
    float rad45 = 45.0f * 0.0174532925f;
    for (int k = 0; k < 3; k++)               /* inner three rings */
    {
        int r = (int)(radius * fracs[k]) + 9;
        int px = cx + (int)(sinf(rad45) * r) + 6;
        int py = cy - (int)(cosf(rad45) * r) - 2;
        int km = (int)(radarRadiusKm * fracs[k] + 0.5f);
        snprintf(buf, sizeof(buf), "%d", km);
        draw_centered_label(draw_ctx, px, py, buf,
                            lv_color_hex(UI_C_SCOPE_TEXT), &lv_font_montserrat_12);
    }
    /* outer ring value + unit just outside the rim at 45 deg (NE corner) */
    {
        int r = radius + 16;
        int px = cx + (int)(sinf(rad45) * r) + 8;
        int py = cy - (int)(cosf(rad45) * r);
        snprintf(buf, sizeof(buf), "%d km", (int)(radarRadiusKm + 0.5f));
        draw_centered_label(draw_ctx, px, py, buf,
                            lv_color_hex(UI_C_SCOPE_TEXT), &lv_font_montserrat_12);
    }

    /* faint crosshair */
    lv_draw_line_dsc_t grid;
    lv_draw_line_dsc_init(&grid);
    grid.color = lv_color_hex(UI_C_SCOPE_DIM);
    grid.width = 1;
    grid.opa   = 140;
    int inner = 8, outer = radius - 26;
    lv_point_t a1 = {cx, cy - outer}, a2 = {cx, cy - inner};
    lv_point_t a3 = {cx, cy + inner}, a4 = {cx, cy + outer};
    lv_point_t b1 = {cx - outer, cy}, b2 = {cx - inner, cy};
    lv_point_t b3 = {cx + inner, cy}, b4 = {cx + outer, cy};
    lv_draw_line(draw_ctx, &grid, &a1, &a2);
    lv_draw_line(draw_ctx, &grid, &a3, &a4);
    lv_draw_line(draw_ctx, &grid, &b1, &b2);
    lv_draw_line(draw_ctx, &grid, &b3, &b4);

    /* receiver position: small ring */
    lv_draw_arc_dsc_t home;
    lv_draw_arc_dsc_init(&home);
    home.color = lv_color_hex(UI_C_SCOPE_TEXT);
    home.width = 2;
    lv_point_t c = {cx, cy};
    lv_draw_arc(draw_ctx, &home, &c, 4, 0, 360);
}

/* ---- tap-to-reveal airport names ---- */
#define AP_REVEAL_MS 6000
static int      apReveal = -1;          /* index into gAirports, -1 = none */
static uint32_t apRevealUntil = 0;

/* Radius in pixels of the faint boundary around an airport, which is also its
   tap area: about 4 km on the ground, but never too small for a finger or big
   enough to swallow the scope when zoomed in. */
static int AirportZonePx(int radius)
{
    int r = (int)(4.0f / radarRadiusKm * radius);
    return LV_CLAMP(22, r, 40);
}

/* Called from the radar tap handler. Returns true if the tap picked an
   airport, whose name tag is then shown for a few seconds. Aircraft on the
   ground never block the airport they are parked at. A second tap while the
   tag is up returns false, so it goes to the aircraft there. Any tap elsewhere
   hides the tag. */
bool Radar_TapAirport(int screenX, int screenY)
{
    if (!radarObject) return false;
    lv_area_t area;
    lv_obj_get_content_coords(radarObject, &area);
    int w = area.x2 - area.x1, h = area.y2 - area.y1;
    int cx = area.x1 + w / 2, cy = area.y1 + h / 2, radius = LV_MIN(w, h) / 2;

    int zone = AirportZonePx(radius);
    int best = -1, bestD2 = zone * zone + 1;
    for (int k = 0; Airports_Visible() && k < gAirportCount; k++)
    {
        int x, y;
        if (!LatLonToRadar(gAirports[k].lat, gAirports[k].lon, radius - 8, &x, &y, NULL)) continue;
        int dx = cx + x - screenX, dy = cy + y - screenY, d2 = dx * dx + dy * dy;
        if (d2 < bestD2) { bestD2 = d2; best = k; }
    }
    uint32_t now = platform_now_ms();
    if (best >= 0 && best == apReveal && (int32_t)(apRevealUntil - now) > 0)
    {
        apRevealUntil = now + AP_REVEAL_MS;
        return false;                                 /* already named: pick an aircraft */
    }
    /* A flying aircraft under the finger wins, unless the finger is on the
       airport's own marker. */
    if (best >= 0 && bestD2 > 12 * 12)
    {
        for (int i = 0; i < gAircraftCount; i++)
        {
            int px, py;
            if (!gAircraft[i].valid || gAircraft[i].onGround ||
                !AircraftToRadar(&gAircraft[i], radius, &px, &py)) continue;
            int dx = cx + px - screenX, dy = cy + py - screenY;
            if (dx * dx + dy * dy < bestD2) { best = -1; break; }
        }
    }
    bool hit = best >= 0;
    bool changed = hit || apReveal >= 0;
    apReveal = best;
    apRevealUntil = now + AP_REVEAL_MS;
    if (changed) Radar_Refresh();
    return hit;
}

/* Airport marker: a short runway bar at its true bearing through a small
   ring, in a neutral colour so it never reads as an aircraft, inside a faint
   boundary of `zone` pixels. */
static void DrawAirport(lv_draw_ctx_t *draw_ctx, int x, int y, int runway_deg, int zone)
{
    lv_draw_arc_dsc_t edge;
    lv_draw_arc_dsc_init(&edge);
    edge.color = lv_color_hex(UI_C_TEXT_2);
    edge.width = 1;
    edge.opa = 110;
    lv_point_t centre = { x, y };
    lv_draw_arc(draw_ctx, &edge, &centre, zone, 0, 360);

    if (runway_deg >= 0)
    {
        float r = runway_deg * 0.0174532925f;
        int dx = (int)lroundf(sinf(r) * 10.0f), dy = (int)lroundf(-cosf(r) * 10.0f);
        lv_draw_line_dsc_t rw;
        lv_draw_line_dsc_init(&rw);
        rw.color = lv_color_hex(UI_C_TEXT_2);
        rw.width = 3;
        rw.round_start = rw.round_end = 1;
        lv_point_t a = { x - dx, y - dy }, b = { x + dx, y + dy };
        lv_draw_line(draw_ctx, &rw, &a, &b);
    }
    lv_draw_arc_dsc_t ring;
    lv_draw_arc_dsc_init(&ring);
    ring.color = lv_color_hex(UI_C_TEXT_2);
    ring.width = 2;
    lv_point_t c = { x, y };
    lv_draw_arc(draw_ctx, &ring, &c, 6, 0, 360);
}

/* ---- label collision avoidance (reset every frame) ---- */
#define LABEL_MAX 96
static lv_area_t labelUsed[LABEL_MAX];
static int labelUsedN = 0;

static void LabelReset(void) { labelUsedN = 0; }

static void LabelBlock(lv_coord_t x1, lv_coord_t y1, lv_coord_t x2, lv_coord_t y2)
{
    if (labelUsedN < LABEL_MAX)
        labelUsed[labelUsedN++] = (lv_area_t){ x1, y1, x2, y2 };
}

static bool LabelFree(const lv_area_t *r, int cx, int cy, int radius)
{
    /* every corner must be inside the scope */
    int lim = (radius - 3) * (radius - 3);
    lv_coord_t xs[2] = { r->x1, r->x2 }, ys[2] = { r->y1, r->y2 };
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 2; j++)
        {
            int dx = xs[i] - cx, dy = ys[j] - cy;
            if (dx * dx + dy * dy > lim) return false;
        }
    for (int k = 0; k < labelUsedN; k++)
        if (r->x1 <= labelUsed[k].x2 && r->x2 >= labelUsed[k].x1 &&
            r->y1 <= labelUsed[k].y2 && r->y2 >= labelUsed[k].y1)
            return false;
    return true;
}

/* Try right, left, above, below the anchor (and diagonals). If `force`,
   fall back to the right-hand spot even when it collides. */
static bool LabelPlace(int cx, int cy, int radius, int ax, int ay,
                       int w, int h, int off, bool force, lv_area_t *out)
{
    const int cand[8][2] = {
        { off, -h / 2 }, { -off - w, -h / 2 },
        { -w / 2, -off - h }, { -w / 2, off },
        { off - 4, -off + 2 - h }, { -off + 4 - w, -off + 2 - h },
        { off - 4, off - 2 }, { -off + 4 - w, off - 2 },
    };
    for (int k = 0; k < 8; k++)
    {
        lv_area_t r = { ax + cand[k][0], ay + cand[k][1],
                        ax + cand[k][0] + w - 1, ay + cand[k][1] + h - 1 };
        if (LabelFree(&r, cx, cy, radius))
        {
            *out = r;
            LabelBlock(r.x1 - 2, r.y1 - 1, r.x2 + 2, r.y2 + 1);
            return true;
        }
    }
    if (!force) return false;
    /* forced: pick whichever side points back toward the centre */
    int dx = (ax > cx) ? -off - w : off;
    *out = (lv_area_t){ ax + dx, ay - h / 2, ax + dx + w - 1, ay - h / 2 + h - 1 };
    LabelBlock(out->x1, out->y1, out->x2, out->y2);
    return true;
}

static void radar_draw_cb(
    lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *draw_ctx = lv_event_get_draw_ctx(e);

    lv_area_t area;
    lv_obj_get_content_coords(obj, &area);

    int width  = area.x2 - area.x1;
    int height = area.y2 - area.y1;
    int cx = area.x1 + width / 2;
    int cy = area.y1 + height / 2;
    int radius = LV_MIN(width, height) / 2;
    lv_point_t center = { .x = cx, .y = cy };

    /* (no filled scope face: its anti-aliased circular mask was one of the
       most expensive parts of every frame and barely visible on the panel) */

    /* inner range rings: thin, dim, solid */
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = lv_color_hex(UI_C_SCOPE_DIM);
    arc.width = 1;
    for (int k = 1; k <= 3; k++)
        lv_draw_arc(draw_ctx, &arc, &center, radius * k / 4, 0, 360);

    /* outer ring: the scope boundary */
    arc.color = lv_color_hex(UI_C_SCOPE);
    arc.width = 2;
    lv_draw_arc(draw_ctx, &arc, &center, radius, 0, 360);

    draw_compass_and_scale(draw_ctx, cx, cy, radius);

    /* sweep: bright leading arm with a fading afterglow trailing behind it.
       sweepAngle decreases each tick (clockwise on screen with the
       cos/-sin mapping below), so the afterglow sits at larger angles. */
    for (int i = GLOW_LINES - 1; i >= 0; i--)
    {
        float angle = sweepAngle + i * GLOW_STEP_DEG;
        if (angle >= 360.0f) angle -= 360.0f;
        float rad = angle * 0.0174532925f;

        lv_draw_line_dsc_t d;
        lv_draw_line_dsc_init(&d);
        d.color = lv_color_hex(UI_C_SCOPE);
        d.width = (i == 0) ? 2 : 1;
        d.opa   = (i == 0) ? 255 : (lv_opa_t)(110 - i * 8);

        lv_point_t p1 = { cx, cy };
        lv_point_t p2 = { cx + (int)(cosf(rad) * (radius - 1)),
                          cy - (int)(sinf(rad) * (radius - 1)) };
        lv_draw_line(draw_ctx, &d, &p1, &p2);
    }

    /* selected-aircraft trail: fading dashed polyline of recent positions */
    if (showSelectedTrail && trailCount >= 2)
    {
        lv_draw_line_dsc_t tl;
        lv_draw_line_dsc_init(&tl);
        tl.width = 2;
        tl.dash_width = 5;
        tl.dash_gap   = 3;
        tl.color = lv_color_hex(UI_C_SELECT);

        for (int k = 1; k < trailCount; k++)
        {
            int ia = (trailHead - trailCount + (k - 1) + TRAIL_MAX) % TRAIL_MAX;
            int ib = (trailHead - trailCount + k       + TRAIL_MAX) % TRAIL_MAX;
            int ax, ay, bx, by;
            if (!LatLonToRadar(trailLat[ia], trailLon[ia], radius, &ax, &ay, NULL) ||
                !LatLonToRadar(trailLat[ib], trailLon[ib], radius, &bx, &by, NULL))
                continue;
            int opa = 40 + (180 * k / trailCount);
            tl.opa = (lv_opa_t)(opa > 255 ? 255 : opa);
            lv_point_t pa = {.x = cx + ax, .y = cy + ay};
            lv_point_t pb = {.x = cx + bx, .y = cy + by};
            lv_draw_line(draw_ctx, &tl, &pa, &pb);
        }
    }

    /* ---- airports ---- */
    static lv_coord_t apx[AIRPORTS_MAX], apy[AIRPORTS_MAX];
    static bool apv[AIRPORTS_MAX];
    int apn = gAirportCount;
    for (int k = 0; k < apn; k++)
    {
        int x = 0, y = 0;
        apv[k] = Airports_Visible() &&
                 LatLonToRadar(gAirports[k].lat, gAirports[k].lon, radius - 8, &x, &y, NULL);
        apx[k] = cx + x; apy[k] = cy + y;
    }

    /* ---- aircraft ---- */
    static lv_coord_t sx[MAX_AIRCRAFT], sy[MAX_AIRCRAFT];
    static bool vis[MAX_AIRCRAFT];
    for (int i = 0; i < gAircraftCount && i < MAX_AIRCRAFT; i++)
    {
        int px = 0, py = 0;
        vis[i] = gAircraft[i].valid && AircraftToRadar(&gAircraft[i], radius, &px, &py);
        sx[i] = cx + px; sy[i] = cy + py;
    }
    /* on the ground, then airports (so parked aircraft can't bury the marker),
       then flying, then the selected one on top */
    for (int pass = 0; pass < 3; pass++)
    {
        for (int i = 0; i < gAircraftCount && i < MAX_AIRCRAFT; i++)
        {
            int layer = (i == selectedAircraft) ? 2 : gAircraft[i].onGround ? 0 : 1;
            if (vis[i] && layer == pass)
                DrawAircraft(draw_ctx, sx[i], sy[i], &gAircraft[i], i == selectedAircraft);
        }
        if (pass == 0)
            for (int k = 0; k < apn; k++)
                if (apv[k]) DrawAirport(draw_ctx, apx[k], apy[k], gAirports[k].runway_deg,
                                        AirportZonePx(radius));
    }

    /* ---- labels, with simple collision avoidance ---- */
    LabelReset();
    {   /* keep labels off the N/E/S/W letters */
        int e = radius - 14;
        LabelBlock(cx - 8, cy - e - 9, cx + 8, cy - e + 9);
        LabelBlock(cx - 8, cy + e - 9, cx + 8, cy + e + 9);
        LabelBlock(cx + e - 8, cy - 9, cx + e + 8, cy + 9);
        LabelBlock(cx - e - 8, cy - 9, cx - e + 8, cy + 9);
    }
    {   /* ...and off the range-ring numbers on the NE radial (see draw_compass_and_scale) */
        float s45 = 0.70710678f;
        for (int k = 1; k <= 3; k++)
        {
            int r = radius * k / 4 + 9;
            int px = cx + (int)(s45 * r) + 6, py = cy - (int)(s45 * r) - 2;
            LabelBlock(px - 12, py - 8, px + 12, py + 8);
        }
        int r = radius + 16;
        int px = cx + (int)(s45 * r) + 8, py = cy - (int)(s45 * r);
        LabelBlock(px - 24, py - 8, px + 24, py + 8);
    }
    for (int i = 0; i < gAircraftCount && i < MAX_AIRCRAFT; i++)   /* glyphs are obstacles */
        if (vis[i] && !gAircraft[i].onGround) LabelBlock(sx[i] - 9, sy[i] - 9, sx[i] + 9, sy[i] + 9);
    for (int k = 0; k < apn; k++)                                     /* ...and so are airports */
        if (apv[k]) LabelBlock(apx[k] - 10, apy[k] - 10, apx[k] + 10, apy[k] + 10);

    const lv_font_t *f12 = &lv_font_montserrat_12;

    /* tapped airport: name tag, placed first (the user just asked for it) */
    if (apReveal >= 0 && apReveal < apn && apv[apReveal] &&
        (int32_t)(apRevealUntil - platform_now_ms()) > 0)
    {
        const Airport *ap = &gAirports[apReveal];
        char l2[32];
        float dLat = ap->lat - radarCenterLat;
        float dLon = (ap->lon - radarCenterLon) * cosf(radarCenterLat * 0.0174532925f);
        float km = sqrtf(dLat * dLat + dLon * dLon) * 111.32f;
        if (GetUnitsImperial()) snprintf(l2, sizeof(l2), "%s  %.1f mi", ap->label, km * 0.621371f);
        else                    snprintf(l2, sizeof(l2), "%s  %.1f km", ap->label, km);
        lv_point_t s1, s2;
        lv_txt_get_size(&s1, ap->name, f12, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_txt_get_size(&s2, l2, f12, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        int w = LV_MAX(s1.x, s2.x) + 12, h = s1.y + s2.y + 6;
        lv_area_t box;
        if (LabelPlace(cx, cy, radius, apx[apReveal], apy[apReveal], w, h,
                       AirportZonePx(radius) + 4, true, &box))
        {
            lv_draw_rect_dsc_t bg;
            lv_draw_rect_dsc_init(&bg);
            bg.bg_color = lv_color_hex(UI_C_SURFACE);
            bg.bg_opa = 235;
            bg.radius = 4;
            bg.border_color = lv_color_hex(UI_C_TEXT_2);
            bg.border_width = 1;
            lv_draw_rect(draw_ctx, &bg, &box);
            lv_draw_label_dsc_t t;
            lv_draw_label_dsc_init(&t);
            t.font = f12;
            t.color = lv_color_hex(UI_C_TEXT);
            lv_area_t r1 = { box.x1 + 6, box.y1 + 3, box.x2, box.y1 + 3 + s1.y };
            lv_draw_label(draw_ctx, &t, &r1, ap->name, NULL);
            t.color = lv_color_hex(UI_C_TEXT_2);
            lv_area_t r2 = { box.x1 + 6, r1.y2, box.x2, r1.y2 + s2.y };
            lv_draw_label(draw_ctx, &t, &r2, l2, NULL);
        }
    }

    /* selected aircraft: two-line data tag, placed first so it wins */
    if (selectedAircraft >= 0 && selectedAircraft < gAircraftCount && vis[selectedAircraft])
    {
        const Aircraft *a = &gAircraft[selectedAircraft];
        char l1[20], l2[32];
        snprintf(l1, sizeof(l1), "%s", a->callsign[0] ? a->callsign : a->icao24);
        if (a->onGround)
            snprintf(l2, sizeof(l2), "on ground");
        else if (GetUnitsImperial())
            snprintf(l2, sizeof(l2), "%.0f ft  %.0f mph", a->predictedAltitude * 3.28084f, a->velocity * 2.23694f);
        else
            snprintf(l2, sizeof(l2), "%.0f m  %.0f km/h", a->predictedAltitude, a->velocity * 3.6f);

        lv_point_t s1, s2;
        lv_txt_get_size(&s1, l1, f12, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_txt_get_size(&s2, l2, f12, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        int w = LV_MAX(s1.x, s2.x) + 12, h = s1.y + s2.y + 6;
        lv_area_t box;
        if (LabelPlace(cx, cy, radius, sx[selectedAircraft], sy[selectedAircraft], w, h, 24, true, &box))
        {
            lv_draw_rect_dsc_t bg;
            lv_draw_rect_dsc_init(&bg);
            bg.bg_color = lv_color_hex(UI_C_SURFACE);
            bg.bg_opa = 230;
            bg.radius = 4;
            bg.border_color = lv_color_hex(UI_C_SELECT);
            bg.border_width = 1;
            bg.border_opa = 160;
            lv_draw_rect(draw_ctx, &bg, &box);

            lv_draw_label_dsc_t t;
            lv_draw_label_dsc_init(&t);
            t.font = f12;
            t.color = lv_color_hex(UI_C_SELECT);
            lv_area_t r1 = { box.x1 + 6, box.y1 + 3, box.x2, box.y1 + 3 + s1.y };
            lv_draw_label(draw_ctx, &t, &r1, l1, NULL);
            t.color = lv_color_hex(UI_C_TEXT);
            lv_area_t r2 = { box.x1 + 6, r1.y2, box.x2, r1.y2 + s2.y };
            lv_draw_label(draw_ctx, &t, &r2, l2, NULL);
        }
    }

    /* airport labels: after the selected tag, before ordinary callsigns */
    {
        lv_draw_label_dsc_t t;
        lv_draw_label_dsc_init(&t);
        t.font = f12;
        t.color = lv_color_hex(UI_C_TEXT_2);
        t.letter_space = 1;
        bool revealing = (int32_t)(apRevealUntil - platform_now_ms()) > 0;
        for (int k = 0; k < apn; k++)
        {
            if (!apv[k] || (revealing && k == apReveal)) continue;
            lv_point_t ts;
            lv_txt_get_size(&ts, gAirports[k].label, f12, 1, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            lv_area_t box;
            if (LabelPlace(cx, cy, radius, apx[k], apy[k], ts.x + 2, ts.y,
                           AirportZonePx(radius) + 4, false, &box))
                lv_draw_label(draw_ctx, &t, &box, gAirports[k].label, NULL);
        }
    }

    /* parked aircraft are obstacles only from here on: a crowd of them must not
       cost the airport its label */
    for (int i = 0; i < gAircraftCount && i < MAX_AIRCRAFT; i++)
        if (vis[i] && gAircraft[i].onGround)
            LabelBlock(sx[i] - 9, sy[i] - 9, sx[i] + 9, sy[i] + 9);

    /* everyone else: callsign only, dropped if there is no free spot */
    if (showAircraftLabels)
    {
        lv_draw_label_dsc_t t;
        lv_draw_label_dsc_init(&t);
        t.font = f12;
        t.color = lv_color_hex(UI_C_TEXT_2);
        for (int i = 0; i < gAircraftCount && i < MAX_AIRCRAFT; i++)
        {
            if (!vis[i] || i == selectedAircraft || !gAircraft[i].callsign[0]) continue;
            lv_point_t ts;
            lv_txt_get_size(&ts, gAircraft[i].callsign, f12, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            lv_area_t box;
            if (LabelPlace(cx, cy, radius, sx[i], sy[i], ts.x + 2, ts.y, 16, false, &box))
                lv_draw_label(draw_ctx, &t, &box, gAircraft[i].callsign, NULL);
        }
    }
}

void Radar_AttachToObject(
    lv_obj_t *obj)
{
    radarObject = obj;

    /* The radar is a draw canvas (no child objects per aircraft), so make
       the whole area clickable and drop ADV_HITTEST (it would block taps
       on the transparent image). Touch selection is resolved in the
       LV_EVENT_CLICKED handler via Radar_PickAircraft. */
    lv_obj_add_flag(radarObject, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(radarObject, LV_OBJ_FLAG_ADV_HITTEST);

    lv_obj_add_event_cb(
        radarObject,
        radar_draw_cb,
        LV_EVENT_DRAW_MAIN,
        NULL);
}

int Radar_PickAircraft(
    int screenX,
    int screenY)
{
    if (!radarObject)
        return -1;

    lv_area_t area;

    lv_obj_get_content_coords(
        radarObject,
        &area);

    int width = area.x2 - area.x1;
    int height = area.y2 - area.y1;

    int cx = area.x1 + width / 2;
    int cy = area.y1 + height / 2;

    int radius =
        LV_MIN(
            width,
            height) /
        2;

    /* finger-tap tolerance: the silhouettes are <= ~34 px across, so 30 px
       is a comfortable target without stealing taps from nearby airports
       (the old 60 px dated from 96 px sprites). */
    const int tolPx = 30;
    int bestDist = tolPx * tolPx;
    int best = -1;
    static lv_coord_t hx[MAX_AIRCRAFT], hy[MAX_AIRCRAFT];
    static bool hit[MAX_AIRCRAFT];

    for (int i = 0;
         i < gAircraftCount;
         i++)
    {
        Aircraft *a =
            &gAircraft[i];

        hit[i] = false;
        if (!a->valid)
            continue;

        int px;
        int py;

        if (!AircraftToRadar(
                a,
                radius,
                &px,
                &py))
        {
            continue;
        }

        int sx = cx + px;
        int sy = cy + py;

        int dx = sx - screenX;
        int dy = sy - screenY;

        int d2 = dx * dx + dy * dy;

        hx[i] = sx;
        hy[i] = sy;
        hit[i] = d2 <= tolPx * tolPx;

        if (d2 <= bestDist)
        {
            bestDist = d2;
            best = i;
        }
    }

    /* Aircraft stacked on (almost) the same spot can't be told apart by touch.
       If one of the stack is already selected, step to the next one, so
       repeated taps go through them all. */
    if (best >= 0 && selectedAircraft >= 0 && selectedAircraft < gAircraftCount &&
        hit[selectedAircraft])
    {
        #define STACKED(i) (hit[i] && LV_ABS(hx[i] - hx[best]) <= 12 && LV_ABS(hy[i] - hy[best]) <= 12)
        if (STACKED(selectedAircraft))
            for (int n = 1; n < gAircraftCount; n++)
            {
                int i = (selectedAircraft + n) % gAircraftCount;
                if (STACKED(i)) return i;
            }
        #undef STACKED
    }

    return best;
}

void Radar_SetCenter(
    float lat,
    float lon,
    float radiusKm)
{
    radarCenterLat = lat;
    radarCenterLon = lon;
    radarRadiusKm = radiusKm;
    apReveal = -1;                 /* the list below is about to change */
    Airports_Update(lat, lon, radiusKm);
}

void Radar_Refresh(void)
{
    if (radarObject)
    {
        lv_obj_invalidate(
            radarObject);
    }
}