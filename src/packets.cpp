#include "packets.h"

#include "defs.h"
#include "beep.h"

float _radioCount = 0;

namespace {
constexpr uint32_t duplicateTime = 2000;
constexpr uint32_t pollInterval = 100;
constexpr uint32_t healthInterval = 60000;
constexpr uint32_t retryInterval = 5000;
constexpr size_t frameSize = 16;

// Heltec WiFi LoRa 32 V2: NSS, DIO0, reset, DIO1. beginFSK resets the same chip.
constexpr uint8_t dio0 = 26;
Module radioModule(18, dio0, 14, 35);
SX1278 radio(&radioModule);

// Only the ISR writes this counter. Multiple edges can refer to one FIFO entry.
volatile uint32_t rxInterrupts = 0;
void IRAM_ATTR setFlag() {
    rxInterrupts = rxInterrupts + 1;
}

bool radioOK(const char* operation, int16_t state) {
    if (state == RADIOLIB_ERR_NONE) return true;
    Serial.printf("TPMS %s failed (%d)\n", operation, state);
    return false;
}

bool configureRadio() {
    byte syncWord[] = {0xA9};
    // MHz, kbps, deviation and bandwidth in kHz, dBm, preamble bits, OOK.
    return radioOK("beginFSK", radio.beginFSK(433.92f, 19.2f, 50, 125, 10, 16, true))
        && radioOK("shaping", radio.setDataShapingOOK(1))
        && radioOK("CRC", radio.setCRC(false))
        && radioOK("trigger", radio.setAFCAGCTrigger(RADIOLIB_SX127X_RX_TRIGGER_RSSI_INTERRUPT))
        && radioOK("sync", radio.setSyncWord(syncWord, sizeof(syncWord)))
        && radioOK("length", radio.fixedPacketLengthMode(frameSize))
        && radioOK("address", radio.disableAddressFiltering())
        && radioOK("encoding", radio.setEncoding(RADIOLIB_ENCODING_NRZ))
        && radioOK("threshold type", radio.setOokThresholdType(RADIOLIB_SX127X_OOK_THRESH_PEAK))
        && radioOK("floor", radio.setOokFixedOrFloorThreshold(0x50))
        && radioOK("decrement", radio.setOokPeakThresholdDecrement(RADIOLIB_SX127X_OOK_PEAK_THRESH_DEC_1_4_CHIP))
        && radioOK("step", radio.setOokPeakThresholdStep(RADIOLIB_SX127X_OOK_PEAK_THRESH_STEP_1_5_DB))
        && radioOK("RSSI smoothing", radio.setRSSIConfig(RADIOLIB_SX127X_RSSI_SMOOTHING_SAMPLES_8));
}
}

void PacketMonitor::begin() {
    if (!_packetLog) {
        _packetLog = new PacketBuff(100);
        _sinceRead = 0;
    }
    if (_listening) radio.clearPacketReceivedAction();

    _radioCount++;
    _listening = configureRadio();
    if (_listening) {
        _lastInterrupt = rxInterrupts;
        radio.setPacketReceivedAction(setFlag);
        _listening = radioOK("startReceive", radio.startReceive());
        if (!_listening) radio.clearPacketReceivedAction();
    }
    _readFailures = 0;
    _sinceValid = 0;
    _sinceCheck = 0;
    _sincePoll = 0;
    Serial.println(_listening ? "TPMS listening" : "TPMS offline, retrying in 5 s");
}

// TST-507 / EezTire E618, see https://github.com/merbanan/rtl_433/pull/2664
static uint8_t tpmsChecksum(const uint8_t (&frame)[8]) {
    uint16_t sum = 0;
    for (size_t i = 1; i < sizeof(frame); ++i) sum += frame[i];

    // Overflow sets bit 7. Without overflow, preserve all eight bits of the sum.
    if (sum > 0xFF) sum |= 0x80;
    return static_cast<uint8_t>(sum);
}

// TST-507 Manchester I (https://github.com/cterwilliger/tst_tpms).
// The 0xA9 sync word consumes the first 01 pair. Restore it and drop two trailing bits.
static bool decodeManchester(const byte* raw, byte* decoded) {
    byte previous = 0x01;
    for (size_t i = 0; i < frameSize; ++i) {
        byte encoded = (previous << 6) | (raw[i] >> 2);
        previous = raw[i];
        if (i % 2 == 0) decoded[i / 2] = 0;
        for (int shift = 6; shift >= 0; shift -= 2) {
            byte pair = (encoded >> shift) & 3;
            if (pair == 0 || pair == 3) return false;
            // 10 encodes zero, 01 encodes one.
            decoded[i / 2] = (decoded[i / 2] << 1) | (pair & 1);
        }
    }
    return true;
}

constexpr uint32_t minFakeTime = 2500;
constexpr uint32_t maxFakeTime = 5000;

void PacketMonitor::queueNextFake() {
    if (_doFakePackets) {
        _fakePacketTime = 0;
        _fakePacketDelay = random(minFakeTime, maxFakeTime);
    }
}

void PacketMonitor::setFakePackets(bool doFakes) {
    _doFakePackets = doFakes;
    queueNextFake();
}

constexpr uint32_t fakeIDs[] = { 0xA2AF7F, 0xA29D51, 0xA2AFC7, 0x75EBD7, 0xA37072, 0x75E6FD, 0x223344, 0x887766 };
float pressureList[] = { 90, 95, 90, 100, 105, 76, 124 };
float tempList[] = { 65, 70, 80, 85, 80, 150, 80, 30 };

void PacketMonitor::makeFakePacket(TPMSPacket* packet) {
    static int16_t idIndex = 0;
    static float tireP[] = { 0.0, 0.05, 0.1, 0.15, 0.2, 0.25, 0.3, 0.35 };

    packet->simulated = true;
    packet->timeStamp = millis();
    packet->rssi = random(-50, -3);
    packet->id = fakeIDs[idIndex];
    packet->pressure = sequenceInterp(pressureList, countof(pressureList), tireP[idIndex]);
    packet->temperature = sequenceInterp(tempList, countof(tempList), tireP[idIndex]);
    packet->lowBattery = false;
    packet->fastLeak = false;
    packet->duplicateCount = random(0, 5) < 4 ? 1:2;

    tireP[idIndex] += 0.01;
    if (tireP[idIndex]>=1.0) {
        tireP[idIndex] -= 1.0;
    }
    idIndex = (idIndex+1) % countof(fakeIDs);
}

bool packetsEqual(TPMSPacket* p1, TPMSPacket* p2) {
    return p1->simulated == p2->simulated && p1->id == p2->id &&
        p1->pressure == p2->pressure && p1->temperature == p2->temperature &&
        p1->lowBattery == p2->lowBattery && p1->fastLeak == p2->fastLeak;
}

bool PacketMonitor::readPacket(TPMSPacket* packet) {
    const uint32_t interrupts = rxInterrupts;
    const bool signaled = interrupts != _lastInterrupt;
    // Check once more before the watchdog could reset a pending packet.
    if (!signaled && _sincePoll < pollInterval && _sinceValid < radioResetInterval) return false;
    _lastInterrupt = interrupts;
    _sincePoll = 0;

    // In FSK/OOK the upper byte is RegIrqFlags2. PayloadReady stays high
    // until the FIFO drains, so a missed rising edge need not cost us a packet.
    const uint8_t flags = radio.getIrqFlags() >> 8;
    const bool ready = flags & RADIOLIB_SX127X_FLAG_PAYLOAD_READY;
    if ((flags & RADIOLIB_SX127X_FLAG_FIFO_OVERRUN) ||
        (ready && (flags & RADIOLIB_SX127X_FLAG_FIFO_EMPTY))) {
        Serial.printf("TPMS clearing invalid FIFO (IRQ2=%02X)\n", flags);
        restartReceive();
        return false;
    }
    if (!ready) return false;

    // skipReceive=true keeps RadioLib from starting RX, flushing the FIFO and
    // returning to standby. Read the signal level before draining the FIFO.
    const int16_t rssi = radio.getRSSI(true, true);
    byte raw[frameSize] = {};
    const int16_t state = radio.readData(raw, sizeof(raw));
    if (!radioOK("readData", state)) {
        if (++_readFailures > 10) resetRadio("repeated read failures", 200);
        else restartReceive();
        return false;
    }

    _readFailures = 0;
    _sinceRead = 0;
    restartReceive();
    if (!signaled) Serial.println("TPMS recovered payload by polling");

    byte decoded[frameSize / 2];
    if (!decodeManchester(raw, decoded)) return false;

    *packet = {};
    packet->timeStamp = millis();
    packet->rssi = rssi;
    packet->duplicateCount = 1;
    const uint8_t expected = tpmsChecksum(decoded);
    if (decoded[0] != expected) {
#ifdef PACKET_DEBUG
        Serial.printf("TPMS checksum mismatch, received %02X, expected %02X\n", decoded[0], expected);
        packet->error = true;
        memcpy(packet->bytes, decoded + 1, sizeof(packet->bytes));
        TPMSPacket last = _packetLog->getSample(0);
        if (last.error) {
            packet->duplicateCount = last.duplicateCount + 1;
            _packetLog->replaceSample(0, *packet);
        } else {
            _packetLog->addSample(*packet);
        }
#endif
        return false;
    }

    packet->id = decoded[1] << 16 | decoded[2] << 8 | decoded[3];
    const uint16_t pressure = (decoded[7] & 0x0F) << 8 | decoded[4];
    packet->pressure = (pressure / 0.4) / 6.895;  // kPa to psi
    packet->temperature = ((decoded[5] - 50) * 1.8) + 32;
    packet->lowBattery = decoded[6] & 0x20;
    packet->fastLeak = decoded[6] & 0x10;
    if (!packet->id || !validTireMeasurement(packet->pressure, packet->temperature)) return false;

    _sinceValid = 0;
    TPMSPacket last = _packetLog->getSample(0);
    if (packet->timeStamp - last.timeStamp < duplicateTime && packetsEqual(packet, &last)) {
        last.duplicateCount++;
        _packetLog->replaceSample(0, last);
        return false;
    }
    _packetLog->addSample(*packet);
    return true;
}

void PacketMonitor::restartReceive() {
    // RadioLib clears the IRQ flags and flushes the FSK FIFO on startReceive.
    if (!radioOK("restart", radio.startReceive())) resetRadio("restart failed", 200);
}

void PacketMonitor::resetRadio(const char* reason, uint16_t beepMs) {
    TPMSPacket resetPacket = {};
    resetPacket.timeStamp = millis();
    resetPacket.pressure = radioResetValue;
    resetPacket.timeSincePacket = _sinceRead;
    _packetLog->addSample(resetPacket);

    // Capture evidence before beginFSK resets the chip. Never advance tire timestamps.
    Serial.printf("TPMS reset (%s) watchdog=%lu ms, raw age=%lu ms, mode=%02X, IRQ=%04lX, DIO0=%d, interrupts=%lu\n",
                  reason, (unsigned long)_sinceValid, (unsigned long)resetPacket.timeSincePacket,
                  radioModule.SPIreadRegister(RADIOLIB_SX127X_REG_OP_MODE),
                  (unsigned long)radio.getIrqFlags(), digitalRead(dio0), (unsigned long)rxInterrupts);
    _beeper.beep(beepMs, false);
    begin();
}

void PacketMonitor::checkRadio() {
    _sinceCheck = 0;
    // Only read registers. A no-argument getRSSI() would leave OOK in standby.
    const int16_t version = radio.getChipVersion();
    const uint8_t opMode = radioModule.SPIreadRegister(RADIOLIB_SX127X_REG_OP_MODE);
    const uint8_t mode = opMode & 0x07;
    if (version != RADIOLIB_SX1278_CHIP_VERSION && version != RADIOLIB_SX1278_CHIP_VERSION_ALT &&
        version != RADIOLIB_SX1278_CHIP_VERSION_RFM9X) {
        Serial.printf("TPMS unexpected chip version %d\n", version);
        resetRadio("chip version", 300);
    } else if ((opMode & 0xE0) != RADIOLIB_SX127X_MODULATION_OOK) {
        resetRadio("modulation changed", 300);
    } else if (mode != RADIOLIB_SX127X_RX) {
        // A fresh startReceive can briefly report synthesizer startup.
        if (mode == RADIOLIB_SX127X_FSRX && _sinceRead < pollInterval) return;
        Serial.printf("TPMS restarting receiver (mode=%02X)\n", opMode);
        restartReceive();
    }
}

bool PacketMonitor::getPacket(TPMSPacket* packet) {
    bool received = false;
    if (!_listening) {
        if (_sinceCheck >= retryInterval) begin();
    } else {
        received = readPacket(packet);
        if (_sinceValid >= radioResetInterval) resetRadio("no valid packets", 500);
        else if (_sinceCheck >= healthInterval) checkRadio();
    }

    if (!received && _doFakePackets && _fakePacketTime > _fakePacketDelay) {
        *packet = {};
        makeFakePacket(packet);
        _packetLog->addSample(*packet);
        queueNextFake();
        return true;
    }
    return received;
}

PacketMonitor _packetMonitor;
