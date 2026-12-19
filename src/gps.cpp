#include "gps.h"
#include <sunset.h>

GPSData _gpsData{};
GPS _gps;

namespace {
constexpr uint16_t configWait = 150;
constexpr uint32_t pollInterval = 25;
constexpr uint32_t staleInterval = 1500;
constexpr uint32_t retryInterval = 5000;
constexpr float mphToKph = 1.609344f;
constexpr float movingThresholdMPH = 2.0f;
constexpr int32_t maxSpeedMmPerSec = 36111; // 130 km/h, in NAV-PVT units

// RTClib supports 2000-2099. Guard the month before isValid() indexes its calendar.
bool validUTC(const UBX_NAV_PVT_data_t& pvt) {
	return pvt.valid.bits.validDate && pvt.valid.bits.validTime &&
		pvt.year >= 2000 && pvt.year <= 2099 && pvt.month >= 1 && pvt.month <= 12 &&
		pvt.day >= 1 && pvt.day <= 31 && pvt.hour < 24 && pvt.min < 60 && pvt.sec < 60;
}

int16_t nextSunEvent(SunSet& sun, Timezone& zone, const DateTime& local, uint32_t utc, bool sunrise) {
	DateTime midnight(local.year(), local.month(), local.day());
	// An Alaska sunset can fall after midnight on the following civil day.
	for (int day = -1; day <= 1; ++day) {
		DateTime date = midnight + TimeSpan(day * 86400);
		sun.setCurrentDate(date.year(), date.month(), date.day());
		double minutes = sunrise ? sun.calcSunrise() : sun.calcSunset();
		if (!isfinite(minutes)) continue; // No crossing during polar day or night.
		uint32_t event = date.unixtime() + (int32_t)(minutes * 60);
		if (event / 60 >= utc / 60) {
			// The offset at the event can differ from the current one on DST weekends.
			return (zone.toLocal(event) / 60) % 1440;
		}
	}
	return -1;
}
}

void GPS::begin() {
	_fakeStart = millis();
	connect();
}

void GPS::connect() {
	_online = _gps.begin(Wire, 0x42, configWait);
	if (_online) {
		// Configure RAM on each connection. Do not write the receiver's flash on retries.
		if (!_gps.setI2COutput(COM_TYPE_UBX, configWait)) Serial.println("GPS UBX output setup failed");
		if (!_gps.setNavigationFrequency(4, configWait)) Serial.println("GPS 4 Hz setup failed");
		_gps.setI2CpollingWait(pollInterval);
		if (!_gps.setDynamicModel(DYN_MODEL_AUTOMOTIVE, configWait)) Serial.println("GPS automotive model unavailable");
		_autoPVT = _gps.setAutoPVT(true, true, configWait);
		if (!_autoPVT) {
			_gps.assumeAutoPVT(false);
			Serial.println("GPS automatic reports unavailable, polling NAV-PVT");
		}
	}
	_lastReport = millis();
	Serial.println(_online ? "GPS waiting for NAV-PVT" : "GPS offline, retrying in 5 s");
}

void GPS::setPowerSaveMode(bool powerSave) {
	if (_online) _gps.powerSaveMode(powerSave, 1100);
}

void GPS::setKPHMode(bool kph) {
	if (_kphMode == kph) return;
	_kphMode = kph;
	_gpsData.speedIsKPH = kph;
	_gpsData.speed = _speedMPH * (kph ? mphToKph : 1.0f);
	speedHistory.reset(); // Never draw two different units on one axis.
}

void GPS::setFakeGPS(bool fakeGPS) {
	_fakeGPS = fakeGPS;
	_fakeStart = millis();
	if (!fakeGPS) selectSource(false);
}

void GPS::selectSource(bool simulated) {
	if (_gpsData.simulated == simulated) return;
	_gpsData = GPSData{};
	_gpsData.simulated = simulated;
	_gpsData.speedIsKPH = _kphMode;
	_speedMPH = NAN;
	speedHistory.reset();
	altitudeHistory.reset();
}

void GPS::loseFix() {
	if (_gpsData.haveFix) Serial.println("GPS fix lost");
	_gpsData.haveFix = _gpsData.haveSpeed = _gpsData.haveAltitude = false;
	_gpsData.movingSeconds = _gpsData.stoppedSeconds = 0;
}

void GPS::recordMotion(float mph) {
	bool moving = mph >= movingThresholdMPH;
	uint32_t now = millis();
	if (!_gpsData.haveSpeed || moving != _moving) _motionStart = now;
	_moving = moving;
	uint32_t seconds = (now - _motionStart) / 1000;
	_gpsData.movingSeconds = moving ? seconds : 0;
	_gpsData.stoppedSeconds = moving ? 0 : seconds;
	_speedMPH = seconds > 5 && mph < 0.5f ? 0 : mph;
	_gpsData.speed = _speedMPH * (_kphMode ? mphToKph : 1.0f);
	_gpsData.haveSpeed = true;

	if (moving || seconds < 3) {
		speedHistory.addSample(_gpsData.speed);
		if (_gpsData.haveAltitude) altitudeHistory.addSample(_gpsData.altitude);
	}
}

void GPS::updateClock(const DateTime& utc) {
	// Refresh on minute boundaries (including DST changes) or after moving
	// about half a kilometre. Avoid scanning the maps on every 4 Hz report.
	bool refresh = !_gpsData.haveTime || utc.unixtime() / 60 != _gpsData.utcTimeDate.unixtime() / 60 ||
		fabsf(_gpsData.latitude - _clockLatitude) >= 0.005f ||
		fabsf(_gpsData.longitude - _clockLongitude) >= 0.005f;
	_gpsData.utcTimeDate = utc;
	_gpsData.haveTime = true;
	if (!refresh) {
		_gpsData.localTimeDate = utc + TimeSpan((int32_t)(_gpsData.zoneOffset * 3600));
		return;
	}

	_clockLatitude = _gpsData.latitude;
	_clockLongitude = _gpsData.longitude;
	Timezone zone = _zoneCalc.timezoneForGPSCoord(_clockLatitude, _clockLongitude, utc.unixtime());
	TimeChangeRule* rule;
	_gpsData.localTimeDate = DateTime(zone.toLocal(utc.unixtime(), &rule));
	_gpsData.zoneOffset = rule->offset / 60.0f;

	SunSet sun;
	sun.setPosition(_gpsData.latitude, _gpsData.longitude, 0);
	_gpsData.sunriseMinutes = nextSunEvent(sun, zone, _gpsData.localTimeDate, utc.unixtime(), true);
	_gpsData.sunsetMinutes = nextSunEvent(sun, zone, _gpsData.localTimeDate, utc.unixtime(), false);
}

void GPS::acceptReport(const UBX_NAV_PVT_data_t& pvt) {
	bool fix = pvt.flags.bits.gnssFixOK && !pvt.flags3.bits.invalidLlh &&
		pvt.fixType >= 2 && pvt.fixType <= 4 &&
		pvt.lat >= -900000000 && pvt.lat <= 900000000 &&
		pvt.lon >= -1800000000 && pvt.lon <= 1800000000;
	if (fix) {
		selectSource(false);
		_fakeStart = millis();
	} else if (_gpsData.simulated) {
		return;
	}

	_gpsData.satellites = pvt.numSV;
	_gpsData.fixType = pvt.fixType;
	if (fix) {
		if (!_gpsData.haveFix) {
			Serial.println("GPS fix acquired");
			_gpsData.haveTime = false; // Recalculate the zone at the recovered position.
		}
		_gpsData.haveFix = _gpsData.haveHadFix = true;
		_gpsData.latitude = pvt.lat / 1e7f;
		_gpsData.longitude = pvt.lon / 1e7f;
		_gpsData.heading = ((pvt.headMot % 36000000 + 36000000) % 36000000) / 1e5f;
		_gpsData.haveAltitude = pvt.fixType != 2;
		if (_gpsData.haveAltitude) {
			_gpsData.altitude = max(-400.0f, min(18000.0f, pvt.hMSL / 304.8f));
		}
		if (pvt.gSpeed >= 0 && pvt.gSpeed <= maxSpeedMmPerSec) {
			recordMotion(pvt.gSpeed / 447.04f);
		} else {
			_gpsData.haveSpeed = false;
			_gpsData.movingSeconds = _gpsData.stoppedSeconds = 0;
		}
	} else {
		loseFix();
	}

	// A receiver can retain valid UTC in a tunnel. Keep the last known position.
	if (_gpsData.haveHadFix && validUTC(pvt)) {
		DateTime utc(pvt.year, pvt.month, pvt.day, pvt.hour, pvt.min, pvt.sec);
		if (utc.isValid()) {
			updateClock(utc);
			return;
		}
	}
	_gpsData.haveTime = false;
}

void GPS::simulate(uint32_t elapsed) {
	static const float altitudes[] = {100, 500, 2500, 2000, 3500, 3500, 6000, 6000, 12000, 5000, 5500, 4500};
	static const float speeds[] = {0, 35, 37, 60, 60, 70, 70, 75, 0, 0, 40, 60};
	selectSource(true);
	_gpsData.haveFix = _gpsData.haveHadFix = _gpsData.haveAltitude = true;
	_gpsData.latitude = 37.7775;
	_gpsData.longitude = -122.416389;
	_gpsData.heading = ((elapsed / 250) % 36) * 10;
	float mph = sequenceInterp(speeds, countof(speeds), (elapsed % 62500) / 62500.0f);
	float feet = sequenceInterp(altitudes, countof(altitudes), (elapsed % 250000) / 250000.0f);
	_gpsData.altitude = isnan(_gpsData.altitude) ? feet : _gpsData.altitude + (feet - _gpsData.altitude) * 0.05f;
	recordMotion(isnan(_speedMPH) ? mph : _speedMPH + (mph - _speedMPH) * 0.05f);
	updateClock(DateTime(2022, 9, 17, 12) + TimeSpan(elapsed / 1000));
}

bool GPS::update() {
	uint32_t now = millis();
	const bool poll = _online && !_autoPVT;
	if (now - _lastPoll < (poll ? 250 : pollInterval)) return _gpsData.haveHadFix;
	_lastPoll = now;

	// Check the gap first so a fresh report after a long pause starts a new
	// motion interval. A no-fix report still proves the I2C link is alive.
	if (now - _lastReport >= staleInterval && !_gpsData.simulated) {
		loseFix();
		_gpsData.haveTime = false;
		_gpsData.satellites = _gpsData.fixType = 0;
	}

	// In automatic mode just check the queue. If the receiver rejected auto
	// output, allow one bounded request per epoch instead of a poll per field.
	if (_online && _gps.getPVT(poll ? 100 : 0)) {
		const auto report = _gps.packetUBXNAVPVT->data;
		_gps.flushPVT();
		if (report.iTOW != _lastEpoch) {
			_lastEpoch = report.iTOW;
			_lastReport = now;
			acceptReport(report);
		}
	}
	if (_fakeGPS && (!_gpsData.haveFix || _gpsData.simulated) &&
			now - _fakeStart >= 2000 && now - _lastFake >= 250) {
		_lastFake = now;
		simulate(now - _fakeStart);
	}
	if (now - _lastReport >= retryInterval) connect();
	return _gpsData.haveHadFix;
}
