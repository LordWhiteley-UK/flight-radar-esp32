/*
 * airports.c — which airports the radar shows.
 *
 * Airports with airline service are built in, worldwide, so you don't need to
 * add those. Put other airfields you want to see in myAirports[]; they are
 * always shown when in range, and replace a built-in one with the same label.
 *
 *   label    shown on the radar (ICAO code, IATA code or a short name)
 *   name     full name
 *   lat/lon  AP_N/AP_S(deg, min) and AP_E/AP_W(deg, min), or plain decimals
 *   runway   true bearing of the main runway, or -1 for none
 */
#include "airports.h"
#include "platform.h"

#include <math.h>
#include <string.h>

static const Airport myAirports[] = {
    /* label   name           latitude          longitude        runway */
    /* { "EGLF", "Farnborough", AP_N(51, 16.5), AP_W(0, 46.6),   60 }, */
    { 0 }      /* keep this last */
};

static const Airport worldAirports[] = {
#include "airports_world.inc"
};
#define WORLD_COUNT ((int)(sizeof(worldAirports) / sizeof(worldAirports[0])))

Airport gAirports[AIRPORTS_MAX];
int     gAirportCount = 0;

/* Airports closer together than this share of the range would overlap on the
   scope; the less important one is left out. Zooming in brings it back. */
#define MIN_GAP 0.15f
#define NEARBY_MAX 512

static float DistKm(float lat1, float lon1, float lat2, float lon2, float kLon)
{
    float dLat = lat2 - lat1, dLon = lon2 - lon1;
    if (dLon > 180.0f)  dLon -= 360.0f;
    if (dLon < -180.0f) dLon += 360.0f;
    dLon *= kLon;
    return sqrtf(dLat * dLat + dLon * dLon) * 111.0f;
}

void Airports_Update(float lat, float lon, float rangeKm)
{
    static short near[NEARBY_MAX];
    int nearCount = 0;
    float kLon = cosf(lat * 0.0174532925f);

    gAirportCount = 0;
    for (const Airport *a = myAirports; a->label && gAirportCount < AIRPORTS_MAX; a++)
        if (DistKm(lat, lon, a->lat, a->lon, kLon) <= rangeKm)
            gAirports[gAirportCount++] = *a;

    for (int i = 0; i < WORLD_COUNT && nearCount < NEARBY_MAX; i++)
        if (DistKm(lat, lon, worldAirports[i].lat, worldAirports[i].lon, kLon) <= rangeKm)
            near[nearCount++] = (short)i;

    /* Take the best one left each time: major airports first, then nearest. */
    while (gAirportCount < AIRPORTS_MAX)
    {
        int best = -1;
        float bestKm = 0.0f;
        for (int n = 0; n < nearCount; n++)
        {
            if (near[n] < 0) continue;
            const Airport *a = &worldAirports[near[n]];
            float km = DistKm(lat, lon, a->lat, a->lon, kLon);
            if (best < 0 || a->large > worldAirports[near[best]].large ||
                (a->large == worldAirports[near[best]].large && km < bestKm))
            {
                best = n;
                bestKm = km;
            }
        }
        if (best < 0) break;

        const Airport *a = &worldAirports[near[best]];
        near[best] = -1;
        bool clear = true;
        for (int k = 0; k < gAirportCount && clear; k++)
            clear = strcmp(a->label, gAirports[k].label) != 0 &&
                    DistKm(a->lat, a->lon, gAirports[k].lat, gAirports[k].lon, kLon) >= rangeKm * MIN_GAP;
        if (clear) gAirports[gAirportCount++] = *a;
    }
}

int Airports_NearestPlace(float lat, float lon)
{
    int best = 0;
    float bestKm = 1.0e9f, kLon = cosf(lat * 0.0174532925f);
    for (int i = 0; i < WORLD_COUNT; i++)
    {
        float km = DistKm(lat, lon, worldAirports[i].lat, worldAirports[i].lon, kLon);
        if (km < bestKm) { bestKm = km; best = i; }
    }
    return worldAirports[best].place;
}

static bool s_visible = true;

bool Airports_Visible(void) { return s_visible; }

void Airports_SetVisible(bool on)
{
    s_visible = on;
    platform_storage_set_u8("ui", "airports", on ? 1 : 0);
}

void Airports_Load(void)
{
    uint8_t v;
    if (platform_storage_get_u8("ui", "airports", &v)) s_visible = v != 0;
}
