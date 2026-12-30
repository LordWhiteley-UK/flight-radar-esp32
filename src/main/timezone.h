/*
 * timezone.h — what the clock shows: local time at the radar's location
 * (default), UTC, or a time zone picked by hand.
 *
 * Choices are numbered 0 = automatic, 1 = UTC, 2... = the time zone table.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define TZ_CHOICE_AUTO 0
#define TZ_CHOICE_UTC  1

void TimeZone_Load(void);

/* Call after the location changes: automatic mode may move to another zone. */
void TimeZone_Update(float lat, float lon);

int  TimeZone_Get(void);
void TimeZone_Set(int choice);
bool TimeZone_IsUtc(void);

/* All choices, one per line, for a drop-down list. */
const char *TimeZone_Options(void);

/* The current choice, for example "Auto: London". */
void TimeZone_Describe(char *out, size_t size);
