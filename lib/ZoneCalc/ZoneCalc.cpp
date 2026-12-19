#include "ZoneCalc.h"

// Seasonal boundaries derived from http://ontimezone.com
#include "ZoneSummer.h"
#include "ZoneWinter.h"

namespace {
bool isInside(FloatPt p, const FloatPt points[], int count) {
    // Cast east. Include only the lower endpoint of each edge so a ray
    // through a vertex counts once at a crossing and twice or zero at a turn.
    // The mainland boundaries are open lines. Islands close explicitly.
    bool inside = false;
    for (int i = 1; i < count; ++i) {
        const FloatPt& a = points[i - 1];
        const FloatPt& b = points[i];
        if ((a.lat > p.lat) == (b.lat > p.lat)) continue;
        float crossing = a.lon + (p.lat - a.lat) * (b.lon - a.lon) / (b.lat - a.lat);
        if (p.lon < crossing) inside = !inside;
    }
    return inside;
}

bool inZone(FloatPt p, const ZoneRec& zone) {
    return p.lat >= zone.latMin && p.lat <= zone.latMax &&
           p.lon >= zone.lonMin && p.lon <= zone.lonMax &&
           isInside(p, zone.pts, zone.numPts);
}

// The old summer map already distinguishes southeastern BC (Alberta time)
// from the Pacific coast and northeastern BC. Use that map year-round on
// the Canadian side of the border after the final spring change.
// https://nrc.canada.ca/en/certifications-evaluations-standards/canadas-official-time/time-zones-daylight-saving-time
// https://www2.gov.bc.ca/gov/content/governments/celebrating-british-columbia/daylight-saving-time
bool westernCanada(FloatPt p) {
    // Alaska shares these latitudes but still observes seasonal time.
    if (p.lat < 48.225f || p.lon >= -90 || inZone(p, AlaskaSummer)) return false;
    if (p.lat >= 60) return p.lon >= -141 && p.lon < -102; // Yukon and NWT
    if (p.lat >= 49) {
        // Keep Minnesota's Northwest Angle on US Central time.
        return p.lat >= 49.4f || p.lon < -95.16f || p.lon > -94.8f;
    }

    // Southern Vancouver Island and the Gulf Islands extend below 49 N.
    // Approximate the water boundary using the International Boundary
    // Commission's 1921 Georgia, Haro and Juan de Fuca Straits turning points.
    static constexpr FloatPt straits[] = {
        {49.0000f, -123.3214f}, {48.8317f, -123.0076f}, {48.7675f, -123.0076f},
        {48.6945f, -123.2670f}, {48.5492f, -123.2180f}, {48.4540f, -123.1590f},
        {48.4233f, -123.1142f}, {48.2845f, -123.2475f}, {48.2250f, -123.5403f},
        {48.2405f, -123.6782f}, {48.2972f, -124.0112f}, {48.4939f, -124.7263f},
        {48.4939f, -126.0000f}, {49.0000f, -126.0000f}, {49.0000f, -123.3214f}
    };
    return p.lon <= -123 && p.lon >= -126 &&
           isInside(p, straits, sizeof(straits) / sizeof(straits[0]));
}
}

float ZoneCalc::zoneOffsetForGPSCoord(float lat, float lon, bool summer, time_t utc) {
    FloatPt p = {lat, lon};
    if (!summer && westernCanada(p)) {
        // Yukon already stopped falling back on 2020-11-01.
        constexpr time_t yukonChange = 1604221200;
        summer = utc >= lastSpringChange ||
                 (utc >= yukonChange && lat >= 60 && inZone(p, PacificSummer));
    }
    const ZoneRec** zones = summer ? zonesSummer : zonesWinter;
    int zoneCount = summer ? SummerZoneCount : WinterZoneCount;
    for (int i = 0; i < zoneCount; ++i) {
        if (inZone(p, *zones[i])) return zones[i]->zoneOffset;
    }

    // East of the Eastern boundary, after the Newfoundland half-hour zone.
    // The winter map alone contains the Saint Pierre and Miquelon enclave.
    if (summer && inZone(p, SaintPierreMiquelon)) return -2;
    if (lat >= 43 && lat <= 60.5f && lon >= -69 && lon <= -51.5f) {
        return summer ? -3 : -4; // Maritimes and most of Labrador
    }
    return 0;
}

Timezone ZoneCalc::timezoneForGPSCoord(float lat, float lon, time_t utc) {
    int daylight = zoneOffsetForGPSCoord(lat, lon, true, utc) * 60;
    int standard = zoneOffsetForGPSCoord(lat, lon, false, utc) * 60;
    TimeChangeRule winter("STD", First, Sun, Nov, 2, standard);
    if (standard == daylight) return Timezone(winter);
    TimeChangeRule summer("DST", Second, Sun, Mar, 2, daylight);
    return Timezone(summer, winter);
}
