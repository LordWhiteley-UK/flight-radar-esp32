#!/usr/bin/env python3
"""Regenerate src/main/airports_world.inc and src/main/timezones.inc.

Airports come from the public-domain OurAirports data, time zones from the
computer's own tz database (/usr/share/zoneinfo) and the timezonefinder package.

    pip install timezonefinder
    curl -LO https://davidmegginson.github.io/ourairports-data/airports.csv
    curl -LO https://davidmegginson.github.io/ourairports-data/runways.csv
    python3 tools/make_airports.py airports.csv runways.csv src/main

Keeps every airport in the world that has scheduled airline service, each with
the time zone it is in.
"""
import csv
import math
import re
import sys
import unicodedata
from collections import Counter

from timezonefinder import TimezoneFinder

NAME_MAX = 34


def ascii_text(s):
    s = s.replace("ß", "ss").replace("ø", "o").replace("Ø", "O").replace("ł", "l").replace("Ł", "L")
    s = s.replace("æ", "ae").replace("Æ", "Ae").replace("đ", "d").replace("Đ", "D").replace("ı", "i")
    s = re.sub("[‘’ʻʼ`´]", "'", s).replace("–", "-").replace("—", "-")
    s = unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode()
    return re.sub(r"\s+", " ", s.replace('"', "'").replace("\\", "")).strip()


def short_name(row):
    s = re.sub(r"\s*\(.*?\)", "", ascii_text(row["name"]))
    s = re.split(r"\s*/\s*", s)[0]
    s = re.sub(r"\s+(Regional|Municipal|International)?\s*(Airport|Airfield|Aerodrome)$", "", s, flags=re.I)
    s = re.sub(r"\s+International$", "", s)
    s = s or ascii_text(row["municipality"]) or row["ident"]
    if len(s) > NAME_MAX:
        return s[:NAME_MAX].rsplit(" ", 1)[0]
    city = re.split(r"[,(/]", ascii_text(row["municipality"]))[0].strip()
    if city and city.lower() not in s.lower() and s.lower() not in city.lower():
        if len(s) + 2 + len(city) <= NAME_MAX:
            s += ", " + city
    return s


def number(s):
    try:
        return float(s)
    except ValueError:
        return None


def bearing(rw):
    """True bearing of a runway, 0-179, or None."""
    t = number(rw["le_heading_degT"])
    if t is None:
        a = [number(rw[k]) for k in ("le_latitude_deg", "le_longitude_deg",
                                     "he_latitude_deg", "he_longitude_deg")]
        if None not in a and a[:2] != a[2:]:
            t = math.degrees(math.atan2((a[3] - a[1]) * math.cos(math.radians(a[0])), a[2] - a[0]))
    if t is None:                       # last resort: the number painted on it (magnetic)
        m = re.match(r"(\d\d?)[LRC]?$", rw["le_ident"])
        t = int(m.group(1)) * 10 if m else None
    return None if t is None else round(t) % 180


def posix_rule(iana):
    """The zone's current rule as a POSIX TZ string the board's C library can read."""
    s = open("/usr/share/zoneinfo/" + iana, "rb").read().rsplit(b"\n", 2)[1].decode()
    if s.startswith("IST-1GMT0"):       # Ireland: written backwards, same clock as the UK
        s = "GMT0IST,M3.5.0/1,M10.5.0"
    s = re.sub(r"/-\d+", "/0", s)       # the board can't read negative change-over times
    name = r"(?:<[^>]+>|[A-Za-z]+)"
    offset = r"-?\d+(?::\d+)?"
    m = re.fullmatch(rf"{name}({offset})(?:{name}({offset})?(,.*))?", s)
    if not m:
        raise SystemExit(f"{iana}: can't parse {s}")
    std, dst, rule = m.groups()
    return f"STD{std}" + (f"DST{dst or ''}{rule}" if rule else "")


def utc_minutes(rule):
    """Standard-time offset from UTC in minutes, east positive."""
    h, _, m = re.match(r"STD(-?\d+(?::\d+)?)", rule).group(1).partition(":")
    total = abs(int(h)) * 60 + int(m or 0)
    return total if h.startswith("-") else -total


def main():
    airports, runways, out = sys.argv[1:4]
    finder = TimezoneFinder()
    longest = {}
    for rw in csv.DictReader(open(runways, encoding="utf-8")):
        b = bearing(rw)
        if rw["closed"] == "1" or b is None:
            continue
        length = number(rw["length_ft"]) or 0
        if length >= longest.get(rw["airport_ident"], (-1, 0))[0]:
            longest[rw["airport_ident"]] = (length, b)

    rows = []
    for a in csv.DictReader(open(airports, encoding="utf-8")):
        if a["scheduled_service"] != "yes" or a["type"] not in ("large_airport", "medium_airport", "small_airport"):
            continue
        label = next((c for c in (a["icao_code"], a["iata_code"], a["ident"])
                      if re.fullmatch(r"[A-Z0-9]{3,4}", c)), None)
        if not label:
            continue
        rows.append((label, short_name(a), float(a["latitude_deg"]), float(a["longitude_deg"]),
                     longest.get(a["ident"], (0, -1))[1], int(a["type"] == "large_airport"),
                     finder.timezone_at(lat=float(a["latitude_deg"]), lng=float(a["longitude_deg"]))))

    rows.sort()
    weight = Counter()
    for r in rows:
        weight[r[6]] += 1 + 10 * r[5]
    places = sorted(weight)                                 # IANA names
    rule = {p: posix_rule(p) for p in places}
    rules = sorted(set(rule.values()), key=lambda r: (utc_minutes(r), r))
    city = {p: p.split("/")[-1].replace("_", " ") for p in places}

    head = "/* Generated by tools/make_airports.py. Do not edit. */\n"
    with open(out + "/airports_world.inc", "w") as f:
        f.write(head)
        for label, name, lat, lon, rw, large, tz in rows:
            f.write(f'{{"{label}","{name}",{lat:.4f}f,{lon:.4f}f,{rw},{large},{places.index(tz)}}},\n')
    with open(out + "/timezones.inc", "w") as f:
        f.write(head + "#ifdef TZ_RULES\n")
        for r in rules:
            biggest = sorted((p for p in places if rule[p] == r), key=lambda p: -weight[p])
            names = city[biggest[0]]
            for p in biggest[1:3]:
                if len(names) + 2 + len(city[p]) <= 21:
                    names += ", " + city[p]
            m = utc_minutes(r)
            utc = f"UTC{'-' if m < 0 else '+'}{abs(m) // 60}" + (f":{m % 60:02d}" if m % 60 else "")
            f.write(f'{{"{utc}  {names}","{r}"}},\n')
        f.write("#endif\n#ifdef TZ_PLACES\n")
        for p in places:
            f.write(f'{{"{city[p]}",{rules.index(rule[p])}}},\n')
        f.write("#endif\n")


if __name__ == "__main__":
    main()
