#pragma once

#include "defs.h"
#include "Arduino.h"
#include <SparkFun_u-blox_GNSS_Arduino_Library.h>
#include <RTClib.h>
#include <ZoneCalc.h>
#include "RingBuff.h"

constexpr uint16_t ringCount = 400;

struct GPSData {
	bool haveFix;
	bool haveHadFix;
	bool haveAltitude;
	bool haveSpeed;
	bool haveTime;
	bool simulated;
	float zoneOffset;
	uint8_t fixType;
	float satellites;
	float latitude;
	float longitude;
	float altitude = NAN;
	float heading;
	float speed = NAN;
	bool speedIsKPH;
	float movingSeconds;
	float stoppedSeconds;
	DateTime utcTimeDate;
	DateTime localTimeDate;
	int16_t sunriseMinutes = -1;
	int16_t sunsetMinutes = -1;
};

class GPS {
	public:
		void begin();
		bool update();

		void setPowerSaveMode(bool powerSave);
		void setFakeGPS(bool fakeGPS);
		bool fakeGPS() { return _fakeGPS; }

		void setKPHMode(bool kph);
		bool isKPHMode() { return _kphMode; }

		RingBuff<int16_t> speedHistory{ringCount};
		RingBuff<int16_t> altitudeHistory{ringCount};

	private:
		void connect();
		void acceptReport(const UBX_NAV_PVT_data_t& pvt);
		void simulate(uint32_t elapsed);
		void selectSource(bool simulated);
		void updateClock(const DateTime& utc);
		void recordMotion(float mph);
		void loseFix();

		SFE_UBLOX_GNSS _gps;
		ZoneCalc _zoneCalc;
		float _clockLatitude = 0;
		float _clockLongitude = 0;
		bool _online = false;
		bool _autoPVT = false;
		uint32_t _lastPoll = 0;
		uint32_t _lastReport = 0;
		uint32_t _lastEpoch = UINT32_MAX;
		uint32_t _motionStart = 0;
		bool _moving = false;
		float _speedMPH = NAN;

		bool _kphMode = false;
		bool _fakeGPS = false;
		uint32_t _fakeStart = 0;
		uint32_t _lastFake = 0;
};

extern GPSData _gpsData;
extern GPS _gps;
