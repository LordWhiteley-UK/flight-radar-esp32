/*
 * airports.c — your local airports. Add, remove or edit rows freely;
 * the radar only draws the ones inside the current range ring.
 *
 *   label    shown on the radar (ICAO code, IATA code or a short name)
 *   name     full name
 *   lat/lon  AP_N/AP_S(deg, min) and AP_E/AP_W(deg, min), or plain decimals
 *   runway   true bearing of the main runway, or -1 for none
 */
#include "airports.h"
#include "platform.h"

const Airport gAirports[] = {
    /* label   name           latitude          longitude        runway */
    { "EGHH", "Bournemouth", AP_N(50, 46.8), AP_W(1, 50.6),   75 },   /* RWY 08/26 */
    { "EGHI", "Southampton", AP_N(50, 57.0), AP_W(1, 21.4),   19 },   /* RWY 02/20 */
    { "EGKK", "Gatwick",     51.1487f,       -0.1857f,        78 },   /* RWY 08/26 */
    { "EGLL", "Heathrow",    51.4707f,       -0.4599f,        90 },   /* RWY 09/27 */
};
const int gAirportCount = sizeof(gAirports) / sizeof(gAirports[0]);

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
