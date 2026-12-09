/*
 * airports.h — fixed airport markers drawn on the radar.
 *
 * Edit the table in airports.c to add your local airports. Positions can be
 * written exactly as they appear on charts, in degrees + decimal minutes:
 *
 *     N50-46.8 / W001-50.6   ->   AP_N(50, 46.8), AP_W(1, 50.6)
 *
 * runway_deg is the TRUE bearing of the main runway (0-179, either end is
 * fine), or -1 to draw just the ring.
 */
#pragma once

#include <stdbool.h>

typedef struct {
    const char *label;      /* shown next to the marker, e.g. "EGHH"   */
    const char *name;       /* full name (for reference / future use)  */
    float lat, lon;         /* decimal degrees, + = N / E               */
    int   runway_deg;       /* true bearing of the runway, -1 = none    */
} Airport;

/* degrees + decimal minutes -> decimal degrees */
#define AP_N(deg, min) ((float)(deg) + (float)(min) / 60.0f)
#define AP_S(deg, min) (-((float)(deg) + (float)(min) / 60.0f))
#define AP_E(deg, min) ((float)(deg) + (float)(min) / 60.0f)
#define AP_W(deg, min) (-((float)(deg) + (float)(min) / 60.0f))

extern const Airport gAirports[];
extern const int     gAirportCount;

/* Settings toggle (persisted in NVS "ui/airports", default on) */
bool Airports_Visible(void);
void Airports_SetVisible(bool on);
void Airports_Load(void);
