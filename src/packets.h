#pragma once

#include <RadioLib.h>

#include "elapsedMillis.h"

// #define PACKET_DEBUG

constexpr uint32_t radioResetInterval = 5 * 60 * 1000;		// 5 minutes

constexpr float radioResetValue = -1003;

inline bool validTireMeasurement(float pressure, float temperature) {
	// Allow the full TST-507 range, including rounding near 198 psi.
	return pressure >= 0 && pressure < 199 && temperature >= -40 && temperature < 180;
}

typedef struct {
	uint32_t timeStamp;
	uint32_t id;
	float pressure;
	float temperature;
	bool lowBattery;
	bool fastLeak;
	int16_t rssi;
	uint16_t duplicateCount;
	bool error;
	bool simulated;
	uint32_t timeSincePacket;
	#ifdef PACKET_DEBUG
		uint8_t bytes[7];
	#endif
} TPMSPacket;

class PacketBuff {
	public:
		PacketBuff(uint16_t bufferSize) { _buffer = new TPMSPacket[bufferSize](); _count = bufferSize; _index=0; _length=0; };

		void addSample(TPMSPacket& data) {
			_buffer[_index] = data;
			_index = (_index + 1) % _count;
			if (_length < _count) _length++;
			_hash++;
		};
		TPMSPacket getSample(uint16_t itemIndex) {
			if (_length == 0) {
				return {};
			}
			int16_t destIndex = _index-1-min((uint16_t)itemIndex, (uint16_t)(_length-1));
			while (destIndex < 0) {
				destIndex += _count;
			}
			return _buffer[destIndex];
		};
		void replaceSample(uint16_t itemIndex, TPMSPacket& data) {
			if (itemIndex < _length) {
				int16_t destIndex = _index-1-itemIndex;
				if (destIndex < 0) {
					destIndex += _count;
				}
				_buffer[destIndex] = data;
				_hash++;
			}
		};
		uint16_t length() { return _length; };
		void clear() { _length = 0; _hash++; };
		uint32_t hash() { return _hash; };

	private:
		TPMSPacket* _buffer;
		uint16_t _count;
		uint16_t _length;
		uint16_t _index;
		uint32_t _hash = 0;
};

class PacketMonitor {
	public:
		void begin();
		bool getPacket(TPMSPacket* packet);

		void setFakePackets(bool doFakes);
		bool fakePackets() { return _doFakePackets; };

		PacketBuff* packetLog() { return _packetLog; }

	private:
		void queueNextFake();
		void makeFakePacket(TPMSPacket* packet);
		bool readPacket(TPMSPacket* packet);
		void checkRadio();
		void restartReceive();
		void resetRadio(const char* reason, uint16_t beepMs);

		bool _listening = false;
		uint32_t _lastInterrupt = 0;
		uint8_t _readFailures = 0;
		elapsedMillis _sincePoll;
		elapsedMillis _sinceCheck;
		elapsedMillis _sinceRead;
		elapsedMillis _sinceValid;

		PacketBuff* _packetLog = NULL;

		bool _doFakePackets = false;
		elapsedMillis _fakePacketTime;
		uint32_t _fakePacketDelay;
};

extern PacketMonitor _packetMonitor;
extern float _radioCount;
