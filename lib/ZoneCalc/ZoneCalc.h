#ifndef _ZONE_CALC_
#define _ZONE_CALC_

#include "Timezone.h"

typedef struct {
    float lat;
    float lon;
} FloatPt;

typedef struct {
    const char* name;
    float zoneOffset;
    int numPts;
    float latMin;
    float latMax;
    float lonMin;
    float lonMax;
    const FloatPt* pts;
} ZoneRec;

class ZoneCalc {
    static constexpr time_t lastSpringChange = 1772964000; // 2026-03-08 10:00 UTC (02:00 PST)

    public:
        // Undated lookups use the latest rules. Pass GPS UTC for earlier readings.
        float zoneOffsetForGPSCoord(float lat, float lon, bool summer, time_t utc = lastSpringChange);
        Timezone timezoneForGPSCoord(float lat, float lon, time_t utc = lastSpringChange);
};

#endif
