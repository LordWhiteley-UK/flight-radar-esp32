/*
 * flight_info.h — aircraft type and route for the selected aircraft.
 *
 * OpenSky's live feed carries neither, so they are looked up on adsbdb.com
 * (free, no key) by ICAO24 address + callsign. Each aircraft is looked up once
 * and kept in a small RAM cache.
 *
 * Routes come from a callsign database, not from the live flight plan, so they
 * can be missing or out of date. One that does not fit the aircraft's position
 * is discarded.
 */
#pragma once

#include <stdbool.h>
#include "opensky_client.h"

typedef enum {
    FLIGHT_INFO_PENDING = 0,   /* not looked up yet, or lookup in progress */
    FLIGHT_INFO_READY,         /* lookup finished; any field may be empty */
    FLIGHT_INFO_FAILED,        /* network/server error; retried later */
} FlightInfoState;

typedef struct {
    char type[40];             /* "Airbus A320neo", "" if unknown */
    char registration[12];
    char operatorName[40];     /* airline, else registered owner */
    bool hasRoute;
    char fromCode[8], toCode[8];     /* IATA code, or ICAO if it has none */
    char fromCity[32], toCity[32];
    float fromLat, fromLon, toLat, toLon;
} FlightInfo;

/* Cached details for an aircraft. Never blocks. Call with the LVGL lock held;
   *info is only valid while it is held and only set for FLIGHT_INFO_READY. */
FlightInfoState FlightInfo_Get(const Aircraft *a, const FlightInfo **info);

/* Look up the selected aircraft if it is not cached yet. Blocks on HTTPS, so
   call it from the fetch task WITHOUT the LVGL lock. */
void FlightInfo_Service(void);

/* Parse an adsbdb reply, filling in only what it contains. */
bool FlightInfo_Parse(const char *json, FlightInfo *out);

/* False when the aircraft is too far off the line between the two airports. */
bool FlightInfo_RoutePlausible(const FlightInfo *fi, float lat, float lon);
