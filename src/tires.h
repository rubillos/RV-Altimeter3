#pragma once

#include "Adafruit_RA8875.h"
#include "defs.h"
#include "packets.h"

constexpr uint32_t temperatureTime = 4000;
constexpr uint32_t sensorTimeout = 20 * 60 * 1000;

enum class TireState { Unpaired, Awaiting, Current, Stale, TimedOut, Simulated };

class TireHandler {
	public:
		void drawTires();
		void showTemperature() { _tempTimer = 0; }
		void recordPacket(const TPMSPacket& packet);
		bool setSensorID(uint16_t index, uint32_t id);
		int16_t indexOfTireAtPoint(tsPoint_t pt);
		void pressTire(uint16_t index);

		void checkSensorData(bool enforceTimeout);
		void restoreSavedTireData();
		void clearSimulated();
		TireState stateForSensor(uint16_t index) const;
		bool isSimulated(uint16_t index) const { return stateForSensor(index) == TireState::Simulated; }

		const char* tireName(uint16_t index, bool shortName=false) const;
		uint32_t idForSensor(uint16_t index) const;
		int16_t indexOfSensor(uint32_t sensorID) const;
		uint16_t pressureColorForSensor(uint16_t index) const;
		uint16_t temperatureColorForSensor(uint16_t index) const;
		String pressureStringForSensor(uint16_t index, bool addPSI=true) const;
		String temperatureStringForSensor(uint16_t index, uint8_t addDegrees=1) const;

	private:
		struct Wheel {
			TireState state = TireState::Unpaired;
			TPMSPacket reading{};
			TPMSPacket demo{};
			bool expired = false;
			bool dirty = false;
		};
		Wheel _wheels[NUM_TIRES]{};
		uint32_t _lastSave = 0;
		elapsedMillis _tempTimer = temperatureTime;

		const TPMSPacket& displayedPacket(uint16_t index) const;
		uint8_t outlineColor(uint16_t index) const;
		const char* statusLabel(uint16_t index) const;
};

extern TireHandler _tireHandler;
