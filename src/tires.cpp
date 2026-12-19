#include "tires.h"
#include "prefs.h"

namespace {
constexpr uint32_t tireDataSaveInterval = 5 * 60 * 1000;
constexpr const char* tireKeys[] = { "tire0", "tire1", "tire2", "tire3", "tire4", "tire5" };
constexpr const char* tireNames[] = {
	"Left Front", "Right Front", "Left Rear Outer", "Left Rear Inner", "Right Rear Inner", "Right Rear Outer"
};

// A single NVS value binds both measurements to the sensor that sent them.
// Old tirePressN/tireTempN values have no ID, source or reliable sign.
struct SavedReading {
	uint32_t id;
	float pressure;
	float temperature;
};

void forgetReading(uint16_t index) {
	if (_preferences.isKey(tireKeys[index])) _preferences.remove(tireKeys[index]);
}

const char* placeholder(TireState state) {
	switch (state) {
		case TireState::Unpaired: return "XX";
		case TireState::Awaiting: return "--";
		case TireState::TimedOut: return "??";
		default: return nullptr;
	}
}
}

void TireHandler::restoreSavedTireData() {
	_lastSave = millis();
	for (uint16_t i = 0; i < NUM_TIRES; ++i) {
		auto& wheel = _wheels[i];
		wheel = {};
		const uint32_t id = idForSensor(i);
		if (!id) continue;
		// Keep the first assignment if older firmware saved duplicates.
		if (id > 0xFFFFFF || indexOfSensor(id) != i) {
			_prefData.sensorIDs[i] = 0;
			continue;
		}
		wheel.state = TireState::Awaiting;
		wheel.reading.timeStamp = _lastSave;
		SavedReading saved{};
		if (_preferences.isKey(tireKeys[i]) &&
		    _preferences.getBytes(tireKeys[i], &saved, sizeof(saved)) == sizeof(saved) &&
		    saved.id == id && validTireMeasurement(saved.pressure, saved.temperature)) {
			wheel.reading.id = id;
			wheel.reading.pressure = saved.pressure;
			wheel.reading.temperature = saved.temperature;
			wheel.state = TireState::Stale;
		}
	}
}

bool TireHandler::setSensorID(uint16_t index, uint32_t id) {
	if (index >= NUM_TIRES || !id || id > 0xFFFFFF) return false;
	if (idForSensor(index) == id) return true;
	if (indexOfSensor(id) >= 0) return false;
	forgetReading(index);
	_prefData.sensorIDs[index] = id;
	_wheels[index] = {};
	_wheels[index].state = TireState::Awaiting;
	_wheels[index].reading.timeStamp = millis();
	_prefs.writePrefs();
	return true;
}

void TireHandler::recordPacket(const TPMSPacket& packet) {
	const int16_t index = indexOfSensor(packet.id);
	if (index < 0 || packet.error || !validTireMeasurement(packet.pressure, packet.temperature)) return;
	auto& wheel = _wheels[index];
	if (packet.simulated) {
		// A demo may overlay the startup display, never a live reading or a timeout.
		if (!wheel.expired && wheel.state != TireState::Current) wheel.demo = packet;
		return;
	}
	wheel.demo = {};
	wheel.reading = packet;
	wheel.state = TireState::Current;
	wheel.expired = false;
	wheel.dirty = true;
}

void TireHandler::clearSimulated() {
	for (auto& wheel : _wheels) wheel.demo = {};
}

void TireHandler::checkSensorData(bool enforceTimeout) {
	const uint32_t now = millis();
	const bool save = enforceTimeout && now - _lastSave >= tireDataSaveInterval;
	if (save) _lastSave = now;
	for (uint16_t i = 0; i < NUM_TIRES; ++i) {
		auto& wheel = _wheels[i];
		if (wheel.state == TireState::Unpaired || wheel.state == TireState::TimedOut) continue;
		const auto& reading = wheel.reading;
		if (wheel.expired || now - reading.timeStamp >= sensorTimeout) {
			// Latch expiry while parked, including across a millis() rollover.
			wheel.expired = true;
			wheel.demo = {};
			if (enforceTimeout) {
				wheel.state = TireState::TimedOut;
				forgetReading(i);
			} else if (wheel.state == TireState::Current) {
				wheel.state = TireState::Stale;
			}
		} else if (save && wheel.dirty && wheel.state == TireState::Current) {
			const SavedReading saved{reading.id, reading.pressure, reading.temperature};
			wheel.dirty = _preferences.putBytes(tireKeys[i], &saved, sizeof(saved)) != sizeof(saved);
		}
	}
}

TireState TireHandler::stateForSensor(uint16_t index) const {
	const auto& wheel = _wheels[index];
	return wheel.demo.simulated ? TireState::Simulated : wheel.state;
}

const TPMSPacket& TireHandler::displayedPacket(uint16_t index) const {
	const auto& wheel = _wheels[index];
	return wheel.demo.simulated ? wheel.demo : wheel.reading;
}

const char* TireHandler::tireName(uint16_t index, bool) const {
	return tireNames[index];
}

uint32_t TireHandler::idForSensor(uint16_t index) const {
	return _prefData.sensorIDs[index];
}

int16_t TireHandler::indexOfSensor(uint32_t id) const {
	if (id) {
		for (uint16_t i = 0; i < NUM_TIRES; ++i) {
			if (idForSensor(i) == id) return i;
		}
	}
	return -1;
}

uint16_t TireHandler::pressureColorForSensor(uint16_t index) const {
	const auto state = stateForSensor(index);
	if (state == TireState::Awaiting) return ORANGE8;
	if (state == TireState::Stale) return DARK_GRAY8;
	if (state == TireState::Simulated) return MAGENTA8;
	if (state != TireState::Current) return RED8;
	const auto& p = displayedPacket(index);
	if (p.fastLeak || p.pressure <= _prefData.alarmPressureMin || p.pressure >= _prefData.alarmPressureMax) return RED8;
	if (p.lowBattery || p.pressure <= _prefData.alarmPressureMin + 5 || p.pressure >= _prefData.alarmPressureMax - 5) return ORANGE8;
	return GREEN8;
}

uint16_t TireHandler::temperatureColorForSensor(uint16_t index) const {
	if (stateForSensor(index) != TireState::Current) return pressureColorForSensor(index);
	const float temperature = displayedPacket(index).temperature;
	if (temperature >= _prefData.alarmTempMax) return RED8;
	if (temperature >= _prefData.alarmTempMax - 5) return YELLOW8;
	return temperature < 33 ? LIGHTBLUE8 : CYAN8;
}

uint8_t TireHandler::outlineColor(uint16_t index) const {
	const auto state = stateForSensor(index);
	if (state == TireState::Simulated) return MAGENTA8;
	if (state == TireState::TimedOut) return RED8;
	if (state != TireState::Current) return WHITE8;
	const auto pressure = pressureColorForSensor(index);
	const auto temperature = temperatureColorForSensor(index);
	if (pressure == RED8 || temperature == RED8) return RED8;
	if (pressure == ORANGE8 || temperature == YELLOW8) return DARKORANGE8;
	return WHITE8;
}

const char* TireHandler::statusLabel(uint16_t index) const {
	if (isSimulated(index)) return "SIM";
	if (stateForSensor(index) != TireState::Current) return nullptr;
	const auto& p = displayedPacket(index);
	if (p.fastLeak) return p.lowBattery ? "LEAK+BAT" : "LEAK";
	return p.lowBattery ? "LOW BAT" : nullptr;
}

String TireHandler::pressureStringForSensor(uint16_t index, bool addPSI) const {
	if (const char* text = placeholder(stateForSensor(index))) return text;
	String str(displayedPacket(index).pressure, 0);
	if (addPSI) str += "psi";
	return str;
}

String TireHandler::temperatureStringForSensor(uint16_t index, uint8_t addDegrees) const {
	if (const char* text = placeholder(stateForSensor(index))) return text;
	String str(displayedPacket(index).temperature, 0);
	if (addDegrees == 1) str += "~";
	else if (addDegrees == 2) str += "\xBA";
	return str;
}

TireHandler _tireHandler;
