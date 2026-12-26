/* flight_info.c — see flight_info.h. Portable: no ESP-IDF APIs. */
#include "flight_info.h"
#include "main.h"
#include "platform.h"
#include "radar.h"
#include "cJSON.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAG            "FlightInfo"
#define API_BASE       "https://api.adsbdb.com/v0"
#define CACHE_SIZE     16
#define RETRY_MS       60000
#define DETOUR_FACTOR  1.25f
#define DETOUR_KM      150.0f

typedef struct {
    bool used;
    char icao24[12];
    char callsign[16];
    FlightInfoState state;
    uint32_t stampMs;          /* when the lookup finished (for retries) */
    uint32_t lastUse;
    FlightInfo info;
} CacheEntry;

/* One block over 16 KB, so that on the board malloc() puts it in PSRAM and
   leaves the scarce internal RAM to Wi-Fi and the display. */
typedef struct {
    char body[16384];              /* HTTP reply (about 1.2 KB in practice) */
    CacheEntry cache[CACHE_SIZE];  /* guarded by the LVGL lock */
} Store;

static Store *store;
static uint32_t useCounter;

static bool store_ready(void)      /* LVGL lock held */
{
    if (!store) store = calloc(1, sizeof(*store));
    return store != NULL;
}

/* ICAO type code -> the name people use. Anything not listed falls back to
   the manufacturer and model from the database. */
static const struct { const char *code, *name; } TYPE_NAMES[] = {
    { "A19N", "Airbus A319neo" },   { "A20N", "Airbus A320neo" },
    { "A21N", "Airbus A321neo" },   { "A318", "Airbus A318" },
    { "A319", "Airbus A319" },      { "A320", "Airbus A320" },
    { "A321", "Airbus A321" },      { "A332", "Airbus A330-200" },
    { "A333", "Airbus A330-300" },  { "A338", "Airbus A330-800neo" },
    { "A339", "Airbus A330-900neo" },
    { "A343", "Airbus A340-300" },  { "A346", "Airbus A340-600" },
    { "A359", "Airbus A350-900" },  { "A35K", "Airbus A350-1000" },
    { "A388", "Airbus A380" },      { "A400", "Airbus A400M Atlas" },
    { "AT45", "ATR 42-500" },       { "AT46", "ATR 42-600" },
    { "AT75", "ATR 72-500" },       { "AT76", "ATR 72-600" },
    { "B37M", "Boeing 737 MAX 7" }, { "B38M", "Boeing 737 MAX 8" },
    { "B39M", "Boeing 737 MAX 9" }, { "B3XM", "Boeing 737 MAX 10" },
    { "B733", "Boeing 737-300" },   { "B734", "Boeing 737-400" },
    { "B735", "Boeing 737-500" },   { "B736", "Boeing 737-600" },
    { "B737", "Boeing 737-700" },   { "B738", "Boeing 737-800" },
    { "B739", "Boeing 737-900" },   { "B744", "Boeing 747-400" },
    { "B748", "Boeing 747-8" },     { "B752", "Boeing 757-200" },
    { "B753", "Boeing 757-300" },   { "B762", "Boeing 767-200" },
    { "B763", "Boeing 767-300" },   { "B764", "Boeing 767-400" },
    { "B772", "Boeing 777-200" },   { "B77L", "Boeing 777-200LR" },
    { "B773", "Boeing 777-300" },   { "B77W", "Boeing 777-300ER" },
    { "B788", "Boeing 787-8" },     { "B789", "Boeing 787-9" },
    { "B78X", "Boeing 787-10" },    { "BCS1", "Airbus A220-100" },
    { "BCS3", "Airbus A220-300" },  { "C17",  "Boeing C-17" },
    { "DH8D", "Dash 8 Q400" },      { "E170", "Embraer E170" },
    { "E75L", "Embraer E175" },     { "E75S", "Embraer E175" },
    { "E190", "Embraer E190" },     { "E195", "Embraer E195" },
    { "E290", "Embraer E190-E2" },  { "E295", "Embraer E195-E2" },
};

/* ---------------- text ---------------- */

/* The panel fonts are ASCII only: drop accents ("Málaga" -> "Malaga"). */
static void copy_ascii(char *dst, size_t cap, const char *src)
{
    static const char latin1[] =   /* U+00C0..U+00FF */
        "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    static const char latinA[] =   /* U+0100..U+017F */
        "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlL"
        "lLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)src;

    while (*p && n + 1 < cap) {
        unsigned c = *p++;
        if (c < 0x80) {
            dst[n++] = (c < 0x20) ? ' ' : (char)c;
            continue;
        }
        int extra = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : (c >= 0xC0) ? 1 : 0;
        unsigned cp = (extra == 3) ? (c & 0x07) : (extra == 2) ? (c & 0x0F) : (c & 0x1F);
        for (int i = 0; i < extra && (*p & 0xC0) == 0x80; i++)
            cp = (cp << 6) | (*p++ & 0x3F);
        if (extra == 0) continue;                     /* stray byte */
        if (cp >= 0xC0 && cp <= 0xFF)        dst[n++] = latin1[cp - 0xC0];
        else if (cp >= 0x100 && cp <= 0x17F) dst[n++] = latinA[cp - 0x100];
        else if (cp == 0x2019)               dst[n++] = '\'';
        else if (cp == 0x2013 || cp == 0x2014) dst[n++] = '-';
        else                                 dst[n++] = '?';
    }
    dst[n] = '\0';
}

static const char *json_str(const cJSON *obj, const char *key)
{
    const cJSON *v = cJSON_GetObjectItem(obj, key);
    return (cJSON_IsString(v) && v->valuestring) ? v->valuestring : "";
}

/* Letters and digits only; OpenSky pads callsigns with spaces. "" when there
   is nothing usable, so the result is always safe to put in a URL. */
static void clean_id(char *dst, size_t cap, const char *src)
{
    size_t n = 0;
    for (; *src && *src != ' ' && n + 1 < cap; src++) {
        if (!isalnum((unsigned char)*src)) { n = 0; break; }
        dst[n++] = *src;
    }
    dst[n] = '\0';
}

/* ---------------- parsing ---------------- */

static bool parse_airport(const cJSON *ap, char *code, size_t codeCap,
                          char *city, size_t cityCap, float *lat, float *lon)
{
    const cJSON *la = cJSON_GetObjectItem(ap, "latitude");
    const cJSON *lo = cJSON_GetObjectItem(ap, "longitude");
    if (!cJSON_IsNumber(la) || !cJSON_IsNumber(lo)) return false;

    const char *c = json_str(ap, "iata_code");
    if (!c[0]) c = json_str(ap, "icao_code");
    if (!c[0]) return false;
    copy_ascii(code, codeCap, c);

    const char *m = json_str(ap, "municipality");
    copy_ascii(city, cityCap, m[0] ? m : json_str(ap, "name"));
    *lat = (float)la->valuedouble;
    *lon = (float)lo->valuedouble;
    return true;
}

bool FlightInfo_Parse(const char *json, FlightInfo *out)
{
    cJSON *root = cJSON_Parse(json);
    const cJSON *resp = cJSON_GetObjectItem(root, "response");
    if (!cJSON_IsObject(resp)) {       /* errors are a plain string */
        cJSON_Delete(root);
        return false;
    }

    const cJSON *ac = cJSON_GetObjectItem(resp, "aircraft");
    if (cJSON_IsObject(ac)) {
        const char *code = json_str(ac, "icao_type");
        const char *name = NULL;
        for (size_t i = 0; i < sizeof(TYPE_NAMES) / sizeof(TYPE_NAMES[0]); i++)
            if (strcmp(code, TYPE_NAMES[i].code) == 0) { name = TYPE_NAMES[i].name; break; }

        if (name) {
            snprintf(out->type, sizeof(out->type), "%s", name);
        } else {
            char full[96];
            snprintf(full, sizeof(full), "%s %s",
                     json_str(ac, "manufacturer"), json_str(ac, "type"));
            copy_ascii(out->type, sizeof(out->type), full[0] == ' ' ? full + 1 : full);
        }
        copy_ascii(out->registration, sizeof(out->registration), json_str(ac, "registration"));
        copy_ascii(out->operatorName, sizeof(out->operatorName), json_str(ac, "registered_owner"));
    }

    const cJSON *fr = cJSON_GetObjectItem(resp, "flightroute");
    if (cJSON_IsObject(fr)) {
        const char *airline = json_str(cJSON_GetObjectItem(fr, "airline"), "name");
        if (airline[0]) copy_ascii(out->operatorName, sizeof(out->operatorName), airline);

        out->hasRoute =
            parse_airport(cJSON_GetObjectItem(fr, "origin"), out->fromCode, sizeof(out->fromCode),
                          out->fromCity, sizeof(out->fromCity), &out->fromLat, &out->fromLon) &&
            parse_airport(cJSON_GetObjectItem(fr, "destination"), out->toCode, sizeof(out->toCode),
                          out->toCity, sizeof(out->toCity), &out->toLat, &out->toLon);
    }

    cJSON_Delete(root);
    return true;
}

static float dist_km(float lat1, float lon1, float lat2, float lon2)
{
    const float D2R = 0.0174532925f;
    float dlat = (lat2 - lat1) * D2R, dlon = (lon2 - lon1) * D2R;
    float h = sinf(dlat / 2) * sinf(dlat / 2) +
              cosf(lat1 * D2R) * cosf(lat2 * D2R) * sinf(dlon / 2) * sinf(dlon / 2);
    if (h > 1.0f) h = 1.0f;
    return 2.0f * 6371.0f * asinf(sqrtf(h));
}

bool FlightInfo_RoutePlausible(const FlightInfo *fi, float lat, float lon)
{
    float direct = dist_km(fi->fromLat, fi->fromLon, fi->toLat, fi->toLon);
    float via = dist_km(fi->fromLat, fi->fromLon, lat, lon) +
                dist_km(lat, lon, fi->toLat, fi->toLon);
    return via <= direct * DETOUR_FACTOR + DETOUR_KM;
}

/* ---------------- cache (LVGL lock held) ---------------- */

static CacheEntry *cache_find(const char *icao24, const char *callsign)
{
    if (!store_ready()) return NULL;
    CacheEntry *cache = store->cache;
    for (int i = 0; i < CACHE_SIZE; i++)
        if (cache[i].used && strcmp(cache[i].icao24, icao24) == 0 &&
            strcmp(cache[i].callsign, callsign) == 0) {
            cache[i].lastUse = ++useCounter;
            return &cache[i];
        }
    return NULL;
}

static CacheEntry *cache_claim(const char *icao24, const char *callsign)
{
    CacheEntry *e = cache_find(icao24, callsign);
    if (e) return e;

    if (!store_ready()) return NULL;
    CacheEntry *cache = store->cache;
    e = &cache[0];                     /* a free slot, else least recently used */
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (!cache[i].used) { e = &cache[i]; break; }
        if (cache[i].lastUse < e->lastUse) e = &cache[i];
    }
    memset(e, 0, sizeof(*e));
    e->used = true;
    e->lastUse = ++useCounter;
    snprintf(e->icao24, sizeof(e->icao24), "%s", icao24);
    snprintf(e->callsign, sizeof(e->callsign), "%s", callsign);
    return e;
}

FlightInfoState FlightInfo_Get(const Aircraft *a, const FlightInfo **info)
{
    char icao[12], call[16];
    clean_id(icao, sizeof(icao), a->icao24);
    clean_id(call, sizeof(call), a->callsign);
    const CacheEntry *e = cache_find(icao, call);
    if (!e) return FLIGHT_INFO_PENDING;
    if (e->state == FLIGHT_INFO_READY && info) *info = &e->info;
    return e->state;
}

/* ---------------- lookup ---------------- */

/* 1 = data parsed, 0 = the database doesn't know it, -1 = try again later */
static int fetch(const char *url, FlightInfo *out)
{
    size_t len = 0;
    int status = platform_http_get(url, NULL, 0, store->body, sizeof(store->body), &len);
    if (status == 200) return FlightInfo_Parse(store->body, out) ? 1 : -1;
    if (status == 400 || status == 404) return 0;
    platform_log(PLAT_LOG_WARN, TAG, "HTTP %d for %s", status, url);
    return -1;
}

void FlightInfo_Service(void)
{
    char icao[12], call[16];
    float lat, lon;

    if (!platform_lvgl_lock(1000)) return;
    if (!store_ready()) { platform_lvgl_unlock(); return; }
    const Aircraft *a = Radar_GetSelectedAircraft();
    if (!a) { platform_lvgl_unlock(); return; }
    clean_id(icao, sizeof(icao), a->icao24);
    clean_id(call, sizeof(call), a->callsign);
    lat = a->latitude;
    lon = a->longitude;
    const CacheEntry *hit = cache_find(icao, call);
    bool needed = icao[0] && (!hit || (hit->state == FLIGHT_INFO_FAILED &&
                              platform_now_ms() - hit->stampMs >= RETRY_MS));
    platform_lvgl_unlock();
    if (!needed) return;

    FlightInfo fi = {0};
    char url[128];
    snprintf(url, sizeof(url), API_BASE "/aircraft/%s%s%s",
             icao, call[0] ? "?callsign=" : "", call);
    int rc = fetch(url, &fi);
    if (rc == 0 && call[0]) {
        /* an unknown airframe hides a known route: ask for the route alone */
        snprintf(url, sizeof(url), API_BASE "/callsign/%s", call);
        rc = fetch(url, &fi);
    }

    if (fi.hasRoute && !FlightInfo_RoutePlausible(&fi, lat, lon)) {
        platform_log(PLAT_LOG_INFO, TAG, "%s: ignoring route %s-%s, aircraft is not near it",
                     call, fi.fromCode, fi.toCode);
        fi.hasRoute = false;
    }

    if (!platform_lvgl_lock(1000)) return;     /* tried again on the next pass */
    CacheEntry *e = cache_claim(icao, call);
    e->state = (rc < 0) ? FLIGHT_INFO_FAILED : FLIGHT_INFO_READY;
    e->stampMs = platform_now_ms();
    e->info = fi;
    UpdateSelectedAircraftUI();
    platform_lvgl_unlock();
}
