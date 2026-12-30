#include "timezone.h"
#include "airports.h"
#include "platform.h"

#include <stdio.h>
#include <string.h>

/* Zones that keep the same clock today share one rule. */
static const struct { const char *label, *rule; } rules[] = {
#define TZ_RULES
#include "timezones.inc"
#undef TZ_RULES
};
#define RULE_COUNT ((int)(sizeof(rules) / sizeof(rules[0])))

/* Indexed by Airport.place */
static const struct { const char *city; unsigned char rule; } places[] = {
#define TZ_PLACES
#include "timezones.inc"
#undef TZ_PLACES
};

static int choice = TZ_CHOICE_AUTO;
static int place = 0;                 /* where the radar is */

static void Apply(void)
{
    platform_set_timezone(choice == TZ_CHOICE_UTC  ? "UTC0" :
                          choice == TZ_CHOICE_AUTO ? rules[places[place].rule].rule
                                                   : rules[choice - 2].rule);
}

/* The rule itself is stored, not its number: a later firmware may have a
   different table. */
void TimeZone_Load(void)
{
    char saved[64];
    choice = TZ_CHOICE_AUTO;
    if (platform_storage_get_str("ui", "tz", saved, sizeof(saved)))
    {
        if (strcmp(saved, "UTC") == 0) choice = TZ_CHOICE_UTC;
        for (int i = 0; i < RULE_COUNT; i++)
            if (strcmp(saved, rules[i].rule) == 0) choice = i + 2;
    }
    Apply();
}

void TimeZone_Update(float lat, float lon)
{
    place = Airports_NearestPlace(lat, lon);
    Apply();
}

int  TimeZone_Get(void)   { return choice; }
bool TimeZone_IsUtc(void) { return choice == TZ_CHOICE_UTC; }

void TimeZone_Set(int c)
{
    if (c < 0 || c >= RULE_COUNT + 2) return;
    choice = c;
    platform_storage_set_str("ui", "tz", c == TZ_CHOICE_AUTO ? "auto" :
                                         c == TZ_CHOICE_UTC  ? "UTC" : rules[c - 2].rule);
    Apply();
}

const char *TimeZone_Options(void)
{
    static char text[RULE_COUNT * 48 + 64];
    if (!text[0])
    {
        size_t n = (size_t)snprintf(text, sizeof(text), "Local time (automatic)\nUTC");
        for (int i = 0; i < RULE_COUNT && n < sizeof(text); i++)
            n += (size_t)snprintf(text + n, sizeof(text) - n, "\n%s", rules[i].label);
    }
    return text;
}

void TimeZone_Describe(char *out, size_t size)
{
    if (choice == TZ_CHOICE_AUTO)     snprintf(out, size, "Auto: %s", places[place].city);
    else if (choice == TZ_CHOICE_UTC) snprintf(out, size, "UTC");
    else                              /* up to the first comma: one city is enough */
        snprintf(out, size, "%.*s", (int)strcspn(rules[choice - 2].label, ","), rules[choice - 2].label);
}
