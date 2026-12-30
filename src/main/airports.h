/*
 * airports.h — airport markers drawn on the radar.
 *
 * The firmware carries every airport in the world that has scheduled airline
 * service (airports_world.inc). Airports_Update() picks the ones around the
 * radar's centre. To add an airfield that isn't in the list, edit the small
 * table in airports.c.
 */
#pragma once

#include <stdbool.h>

typedef struct {
    const char *label;      /* shown next to the marker, e.g. "EGHH"   */
    const char *name;       /* shown when the airport is tapped         */
    float lat, lon;         /* decimal degrees, + = N / E               */
    short runway_deg;       /* true bearing of the runway, -1 = none    */
    bool  large;            /* major airport: kept first when crowded   */
    short place;            /* time zone (built-in airports only)       */
} Airport;

/* degrees + decimal minutes -> decimal degrees */
#define AP_N(deg, min) ((float)(deg) + (float)(min) / 60.0f)
#define AP_S(deg, min) (-((float)(deg) + (float)(min) / 60.0f))
#define AP_E(deg, min) ((float)(deg) + (float)(min) / 60.0f)
#define AP_W(deg, min) (-((float)(deg) + (float)(min) / 60.0f))

/* The airports currently on the scope. */
#define AIRPORTS_MAX 32
extern Airport gAirports[AIRPORTS_MAX];
extern int     gAirportCount;

/* Refill gAirports[] for a new centre or range. */
void Airports_Update(float lat, float lon, float rangeKm);

/* Time zone index (see timezone.c) of the airport nearest a position. */
int Airports_NearestPlace(float lat, float lon);

/* Settings toggle (persisted in NVS "ui/airports", default on) */
bool Airports_Visible(void);
void Airports_SetVisible(bool on);
void Airports_Load(void);
