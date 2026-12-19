// Exercise the firmware against a controllable stream of u-blox navigation reports.
// The clock, time zone polygons, solar calculations and ring buffers are real.
#include "gps.h"
#include <cassert>

uint32_t testMillis = 0;
using Receiver = SFE_UBLOX_GNSS;
using Report = UBX_NAV_PVT_data_t;

void tick(uint32_t ms) {
    testMillis += ms;
    assert(_gps.update() == _gpsData.haveHadFix);
}

void send(Report report, uint32_t ms = 250) {
    static uint32_t epoch = 0;
    report.iTOW = epoch;
    epoch += 250;
    Receiver::packet.data = report;
    Receiver::unread = true;
    tick(ms);
    assert(!Receiver::unread);
}

Report sample() {
    Report r{};
    r.lat = 377775000;
    r.lon = -1224163890;
    r.hMSL = -30480;
    r.gSpeed = 26822;
    r.headMot = -9000000;
    r.numSV = 12;
    r.fixType = 3;
    r.flags.bits.gnssFixOK = true;
    r.valid.bits.validDate = r.valid.bits.validTime = true;
    r.year = 2026;
    r.month = 11;
    r.day = 1;
    r.hour = 8;
    r.min = 30;
    return r;
}

void checkStartup() {
    _gps.setKPHMode(true); // Preferences load before GPS initialization.
    Receiver::connected = false;
    _gps.begin();
    tick(4975);
    assert(Receiver::attempts == 1 && !Receiver::polls && !_gpsData.haveHadFix);
    Receiver::connected = true;
    Receiver::autoOK = false;
    tick(25);
    assert(Receiver::attempts == 2 && !Receiver::polls);
    tick(225);
    assert(!Receiver::polls);
    send(Report{}, 25); // One bounded request when automatic reporting failed.
    assert(Receiver::polls == 1);
    Receiver::autoOK = true;
    tick(5000);
    assert(Receiver::attempts == 3 && Receiver::polls == 2);

    Report r{};
    for (int i = 0; i < 40; ++i) send(r);
    assert(!_gpsData.haveHadFix && !_gpsData.haveTime && Receiver::attempts == 3);
    r = sample();
    r.fixType = 5;
    send(r);
    assert(!_gpsData.haveHadFix);
    r.fixType = 2;
    send(r);
    assert(_gpsData.haveFix && _gpsData.haveSpeed && !_gpsData.haveAltitude);
    assert(isnan(_gpsData.altitude) && !_gps.altitudeHistory.sampleCount());
    assert(_gpsData.speedIsKPH && fabs(_gpsData.speed - 96.56f) < 0.01);
    assert(_gpsData.heading == 270 && _gpsData.satellites == 12);
    r.fixType = 3;
    send(r);
    assert(_gpsData.haveAltitude && _gps.altitudeHistory.getSample(0) == -100);
    _gps.setKPHMode(false);
    assert(!_gpsData.speedIsKPH && fabs(_gpsData.speed - 60) < 0.01);
    assert(!_gps.speedHistory.sampleCount() && _gps.altitudeHistory.sampleCount() == 1);
}

void checkFreshness() {
    Report r = sample();
    send(r);
    const auto n = _gps.speedHistory.sampleCount();
    const auto altitude = _gpsData.altitude;
    const auto lat = _gpsData.latitude;
    tick(25);
    assert(_gpsData.haveFix && _gps.speedHistory.sampleCount() == n);
    Receiver::unread = true; // Replay the same epoch, even with changed fields.
    Receiver::packet.data.gSpeed = 0;
    tick(1450);
    assert(_gpsData.haveFix && _gpsData.speed > 59 && _gps.speedHistory.sampleCount() == n);
    tick(25);
    assert(!_gpsData.haveFix && _gpsData.haveHadFix && !_gpsData.haveTime);
    assert(!_gpsData.haveSpeed && !_gpsData.haveAltitude && !_gpsData.movingSeconds);
    assert(_gpsData.altitude == altitude && _gps.speedHistory.sampleCount() == n);
    tick(3500);
    assert(Receiver::attempts == 4);
    send(r);
    assert(_gpsData.haveFix && _gpsData.movingSeconds == 0);
    r.flags3.bits.invalidLlh = true;
    r.lat = r.lon = r.hMSL = 0;
    r.headMot = 90;
    send(r);
    assert(!_gpsData.haveFix && _gpsData.haveTime && _gpsData.latitude == lat);
    assert(_gpsData.altitude == altitude && _gpsData.heading == 270);
    r = sample();
    r.flags.bits.gnssFixOK = false;
    send(r);
    assert(!_gpsData.haveFix);
    r = sample();
    r.gSpeed = 50000;
    send(r);
    assert(_gpsData.haveFix && !_gpsData.haveSpeed && _gps.speedHistory.sampleCount() == n + 1);
    r.gSpeed = 700; // 1.57 mph, 2.52 kph. Still below the motion threshold.
    _gps.setKPHMode(true);
    for (int i = 0; i < 30; ++i) send(r);
    assert(_gpsData.movingSeconds == 0 && _gpsData.stoppedSeconds == 7);
    assert(_gps.speedHistory.sampleCount() == 12);
    r.gSpeed = 200;
    send(r);
    assert(_gpsData.speed == 0);
    r = sample();
    send(r);
    send(r, 1000);
    assert(_gpsData.movingSeconds == 1);
    send(r, 3000);
    assert(_gpsData.movingSeconds == 0 && _gpsData.haveSpeed);
}

void checkSpeedLimits() {
    Report r = sample();
    for (int kph = 0; kph <= 1; ++kph) {
        _gps.setKPHMode(kph);
        r.gSpeed = 36000; // Just over 80 mph, just under 130 km/h.
        send(r);
        assert(_gpsData.haveSpeed && _gpsData.speedIsKPH == kph);
        assert(fabs(_gpsData.speed - (kph ? 129.6f : 80.53f)) < 0.01f);
        r.gSpeed = 36111;
        send(r);
        assert(_gpsData.haveSpeed);
        const auto count = _gps.speedHistory.sampleCount();
        r.gSpeed = 36112;
        send(r);
        assert(!_gpsData.haveSpeed && !_gpsData.movingSeconds);
        r.gSpeed = -1;
        send(r);
        assert(!_gpsData.haveSpeed && _gps.speedHistory.sampleCount() == count);
    }
}

void checkClock() {
    Report r = sample();
    for (int i = 0; i < 4; ++i) {
        send(r);
        assert(_gpsData.haveTime && _gpsData.zoneOffset == -7);
        assert(_gpsData.localTimeDate.hour() == 1 && _gpsData.localTimeDate.minute() == r.min);
        ++r.min;
    }
    const auto sunrise = _gpsData.sunriseMinutes;
    assert(sunrise > 360 && sunrise < 420);
    r.hour = 9;
    r.min = 0;
    send(r);
    assert(_gpsData.zoneOffset == -8 && _gpsData.localTimeDate.hour() == 1);
    assert(_gpsData.sunriseMinutes == sunrise); // Same event despite fall-back.
    r.month = 3;
    r.day = 8;
    r.hour = 9;
    r.min = 59;
    send(r);
    assert(_gpsData.zoneOffset == -8 && _gpsData.localTimeDate.hour() == 1);
    r.hour = 10;
    r.min = 0;
    send(r);
    assert(_gpsData.zoneOffset == -7 && _gpsData.localTimeDate.hour() == 3);
    r.valid.bits.validTime = false;
    send(r);
    assert(!_gpsData.haveTime && _gpsData.haveFix);
    r.valid.bits.validTime = true;
    r.month = 13;
    send(r);
    assert(!_gpsData.haveTime);
    r.month = 2;
    r.day = 30;
    send(r);
    assert(!_gpsData.haveTime);
    r.day = 1;
    r.lat = 475617000;
    r.lon = -527128000;
    send(r);
    assert(_gpsData.zoneOffset == -3.5f && _gpsData.localTimeDate.minute() == 30);
    r.month = 6;
    r.day = 21;
    r.lat = 713000000;
    r.lon = -1567900000;
    send(r);
    assert(_gpsData.sunriseMinutes == -1 && _gpsData.sunsetMinutes == -1);
}

float offsetAt(float lat, float lon, const DateTime& date) {
    ZoneCalc map;
    Timezone zone = map.timezoneForGPSCoord(lat, lon, date.unixtime());
    TimeChangeRule* rule;
    zone.toLocal(date.unixtime(), &rule);
    return rule->offset / 60.0f;
}

void checkZones() {
    const DateTime winter(2026, 12, 1, 12), summer(2026, 6, 1, 12);
    ZoneCalc map;
    assert(map.zoneOffsetForGPSCoord(49.2827f, -123.1207f, false) == -7);
    assert(map.zoneOffsetForGPSCoord(48.4283f, -123.3656f, true) == -7);
    // This latitude rounds to an exact vertex on the Nevada/Utah border.
    // The ray from California must cross it once, just as it does either side.
    for (int i = -1; i <= 1; ++i) {
        float lat = (380756836 + i * 40) / 1e7f;
        assert(offsetAt(lat, -121.8f, winter) == -8);
        assert(offsetAt(lat, -121.8f, summer) == -7);
    }
    assert(offsetAt(49.2827f, -123.1207f, DateTime(2026, 3, 8, 9, 59)) == -8);
    assert(offsetAt(49.2827f, -123.1207f, DateTime(2026, 3, 8, 10)) == -7);
    assert(offsetAt(48.4283f, -123.3656f, DateTime(2025, 12, 1)) == -8);
    assert(offsetAt(49.2827f, -123.1207f, winter) == -7); // Vancouver
    assert(offsetAt(48.4283f, -123.3656f, winter) == -7); // Victoria
    assert(offsetAt(49.887f, -119.496f, winter) == -7);   // Kelowna
    assert(offsetAt(55.76f, -120.23f, winter) == -7);     // Dawson Creek
    assert(offsetAt(49.09f, -116.51f, winter) == -7);     // Creston
    assert(offsetAt(49.508f, -115.767f, winter) == -6);   // Cranbrook
    assert(offsetAt(51.295f, -116.97f, winter) == -6);    // Golden
    assert(offsetAt(51.05f, -114.06f, winter) == -6);     // Calgary
    assert(offsetAt(60.72f, -135.05f, winter) == -7);     // Whitehorse
    assert(offsetAt(60.72f, -135.05f, DateTime(2025, 12, 1)) == -7);
    assert(offsetAt(62.45f, -114.38f, winter) == -6);     // Yellowknife
    assert(offsetAt(49.89f, -97.14f, winter) == -5);      // Winnipeg
    assert(offsetAt(49.35f, -94.98f, winter) == -6);      // Northwest Angle, MN
    assert(offsetAt(48.98f, -123.07f, winter) == -8);     // Point Roberts, WA
    assert(offsetAt(48.534f, -123.02f, winter) == -8);    // San Juan Island, WA
    assert(offsetAt(58.30f, -134.42f, winter) == -9);     // Juneau, AK
    assert(offsetAt(44.65f, -63.58f, winter) == -4);      // Halifax
    assert(offsetAt(44.65f, -63.58f, summer) == -3);
    assert(offsetAt(46.23f, -63.13f, summer) == -3);      // Charlottetown
    assert(offsetAt(46.08f, -64.77f, winter) == -4);      // Moncton
    assert(offsetAt(53.30f, -60.37f, winter) == -4);      // Goose Bay
    assert(offsetAt(46.78f, -56.17f, summer) == -2);      // Saint Pierre
    assert(offsetAt(46.78f, -56.17f, winter) == -3);
    assert(offsetAt(47.56f, -52.71f, winter) == -3.5f);   // St. John's
    assert(offsetAt(47.56f, -52.71f, summer) == -2.5f);
    assert(offsetAt(44.9f, -66.99f, winter) == -5);       // Eastport, ME
    assert(offsetAt(0, 0, winter) == 0);

    // US and Canadian clocks diverge even within the same UTC minute.
    Report r = sample();
    r.hour = 9;
    r.min = 0;
    r.lat = 492827000;
    r.lon = -1231207000;
    send(r);
    assert(_gpsData.zoneOffset == -7 && _gpsData.localTimeDate.hour() == 2);
    r.lat = 487500000;
    r.lon = -1224800000;
    send(r);
    assert(_gpsData.zoneOffset == -8 && _gpsData.localTimeDate.hour() == 1);
}

void checkSimulation() {
    Report r{};
    _gps.setFakeGPS(true);
    for (int i = 0; i < 8; ++i) send(r);
    assert(_gpsData.simulated && _gpsData.haveHadFix && _gpsData.haveFix);
    assert(_gpsData.haveTime && _gpsData.speedIsKPH && _gps.speedHistory.sampleCount() == 1);
    tick(12 * 3600 * 1000);
    assert(_gpsData.utcTimeDate.day() == 18 && _gpsData.utcTimeDate.hour() == 0);
    _gps.setFakeGPS(false);
    assert(!_gpsData.haveHadFix && !_gpsData.haveTime && !_gps.speedHistory.sampleCount());
    _gps.setFakeGPS(true);
    tick(2000);
    assert(_gpsData.haveHadFix && _gpsData.simulated);
    send(sample());
    assert(!_gpsData.simulated && _gpsData.haveFix && _gps.speedHistory.sampleCount() == 1);
    _gps.setFakeGPS(false);
    assert(_gpsData.haveFix);
}

int main() {
    checkStartup();
    checkFreshness();
    checkSpeedLimits();
    checkClock();
    checkZones();
    checkSimulation();
    testMillis = UINT32_MAX - 500;
    send(sample());
    tick(1000);
    assert(_gpsData.haveFix);
    tick(500);
    assert(!_gpsData.haveFix);
    float values[] = {1, 2};
    assert(sequenceInterp(values, 2, 1.0f) == 1);
}
