#include "packets.h"

#include "SimplyAtomic.h"
#include "defs.h"
#include "tires.h"
#include "beep.h"

#include "beep.h"

constexpr uint32_t duplicateTime = 2000;

// https://github.com/cterwilliger/tst_tpms

// Heltec WiFi LoRa has the following connections:
// NSS pin:   18 (CS)        GPIO18
// DIO0 pin:  26 (irq)       GPIO26
// RESET pin: 14 (RST 1278)  GPIO14
// DIO1 pin:  35 (clk)       GPIO35
// DIO2 pin:  34 (data)      GPIO34
SX1278 radio = new Module(18, 26, 14, 35);
float _radioCount = 0;

uint32_t receivedPacket = 0; // count packets

volatile uint32_t packetReceiveCount = 0;
volatile uint32_t packetProcessCount = 0;

elapsedMillis lastPacketRecv;
elapsedMillis lastRecv;

// this function is called when a complete packet is received by the module
void ICACHE_RAM_ATTR setFlag(void) {
    packetReceiveCount = packetReceiveCount + 1;
}

void PacketMonitor::begin() {
    if (_packetLog == NULL) {
        _packetLog = new PacketBuff(100);
    }

    if (_radioCount++ > 0) {
        radio = new Module(18, 26, 14, 35);
    }

    packetReceiveCount = 0;
    packetProcessCount = 0;

    radio.beginFSK();
    radio.setOOK(true);
    radio.setDataShapingOOK(1); // ?
    radio.setFrequency(433.92);
    radio.setBitRate(19.2);
    radio.setFrequencyDeviation(50);
    radio.setRxBandwidth(125);
    radio.setCRC(false);
    radio.setAFCAGCTrigger(RADIOLIB_SX127X_RX_TRIGGER_RSSI_INTERRUPT);

    byte syncWord[] = {0xA9};
    radio.setSyncWord(syncWord, 1);

    radio.fixedPacketLengthMode(16);
    radio.disableAddressFiltering();
    radio.setEncoding(RADIOLIB_ENCODING_NRZ);
    radio.setOokThresholdType(RADIOLIB_SX127X_OOK_THRESH_PEAK);
    radio.setOokFixedOrFloorThreshold(0x50);   
    radio.setOokPeakThresholdDecrement(RADIOLIB_SX127X_OOK_PEAK_THRESH_DEC_1_4_CHIP);
    radio.setOokPeakThresholdStep(RADIOLIB_SX127X_OOK_PEAK_THRESH_STEP_1_5_DB);
    radio.setRSSIConfig(RADIOLIB_SX127X_RSSI_SMOOTHING_SAMPLES_8);

    radio.setDio0Action(setFlag, 1);
    // radio.setPacketReceivedAction(setFlag); // ?

    lastPacketRecv = 0;
    lastRecv = 0;

    // start listening for packets
    Serial.print(F("PacketMonitor: Starting to listen ...\n"));
    radio.startReceive();
}

bool computeChecksum(uint8_t *array, bool show=false) {
    uint16_t byteSum = array[1] + array[2] + array[3] + array[4] + array[5] + array[6] + array[7];
    uint16_t checkSum = ((byteSum & 0xFF00) ? 0x80 : 0x00) | (byteSum & 0x7F);
    bool match = checkSum == array[0];

    if (show) {
        Serial.printf("Checksum - %s: byteSum=0x%X, checkSum=0x%X, byte0=0x%X\n", (match) ? "Match":"FAIL", byteSum, checkSum, array[0]);
    }

    return match;
}

void decodeManI(byte *array, int size) { 
    // array of all possible Manchester I values
    byte manIarray[16] = {0xAA, 0xA9, 0xA6, 0xA5, 0x9A, 0x99, 0x96, 0x95, 0x6A, 0x69, 0x66, 0x65, 0x5A, 0x59, 0x56, 0x55};
    int k = 0;

    // convert each Manchester I byte to it's NRZ equivalent
    for ( int i = 0; i < size; i=i+2 ) { // look at every 2 bytes in the payload
        for ( int j = 0; j < 16; j++ ) {
            if ( array[i] == manIarray[j] ) { // search for ManI pattern
                array[k] = j << 4; // shift left one nibble, put back into passed array
            }
        } 

        for ( int j = 0; j < 16; j++ ) {
            if ( array[i+1] == manIarray[j] ) {
                array[k] = array[k] | j; // combine previous nibble with this one
            }
        }
        k++;
    }
}

// shiftBlockRight: bit shift entire payload right by 2 bits and pre-pend 0b01 to restore what the packet engine removed (sync word)
void shiftBlockRight(byte *inBytes, byte *outBytes, int size, short bitShift) {
    for (int index=0; index < size; index++) {
        byte newByteMSB = (byte)(inBytes[index] >> bitShift);
        byte newByteLSB = (byte)((index==0)?((byte)0x01):(inBytes[index-1]));       
        newByteLSB = (byte) (newByteLSB << (8-bitShift));
        outBytes[index] = (byte) ( newByteMSB | newByteLSB);
    }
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
    return p1->id==p2->id && p1->pressure==p2->pressure && p1->temperature==p2->temperature && p1->lowBattery==p2->lowBattery && p1->fastLeak==p2->fastLeak;
}

bool PacketMonitor::getPacket(TPMSPacket* packet) {
    static TPMSPacket lastPacket;
    static uint32_t lastInterruptCount = 0;
    static elapsedMillis interruptCheckTimer;
    bool result = false;

    // Check if interrupts have stopped coming (potential radio lockup)
    if (interruptCheckTimer > 30000) { // Check every 30 seconds
        if (packetReceiveCount == lastInterruptCount) {
            // No interrupts in 30 seconds, but we might still be receiving valid packets
            // This could indicate interrupt handler issues
            Serial.printf("Warning: No interrupts for 30s (count=%d)\n", packetReceiveCount);
        }
        lastInterruptCount = packetReceiveCount;
        interruptCheckTimer = 0;
    }

    if (_doFakePackets && _fakePacketTime > _fakePacketDelay) {
        makeFakePacket(packet);
        _packetLog->addSample(*packet);
        queueNextFake();
        result = true;
    }

    while (!result && (packetReceiveCount != packetProcessCount)) {
        // Serial.printf("getPacket: %d packets available (%d, %d)\n", packetReceiveCount-packetProcessCount, packetReceiveCount, packetProcessCount);
        packetProcessCount = packetProcessCount + 1;
        
        static uint16_t consecutiveFailures = 0;

        byte byteArr[16];
        int state = radio.readData(byteArr, 16);

        if (state == RADIOLIB_ERR_NONE) {
            // Reset failure counter on successful read
            consecutiveFailures = 0;
            
            // Serial.printf("Received data\n");
            receivedPacket++;

            lastRecv = 0;

            byte newPacket[16];
            shiftBlockRight(byteArr, newPacket, 16, 2);      
            decodeManI(newPacket, 16);

            if (computeChecksum(newPacket, false)) {
                packet->timeStamp = millis();
                packet->rssi = radio.getRSSI(true, true);
                packet->duplicateCount = 1;
                packet->error = false;

                packet->id = newPacket[1]<<16 | newPacket[2]<<8 | newPacket[3];

                float press = (newPacket[7] & 0x0F) << 8 | newPacket[4];
                packet->pressure = (press / 0.4) / 6.895;  // kPa then psi

                packet->temperature = ((newPacket[5] - 50) * 1.8) + 32;  // deg C to F

                packet->lowBattery = (newPacket[6] & 0x20) != 0;
                packet->fastLeak = (newPacket[6] & 0x10) != 0;

                if (packet->id!=0 && packet->pressure<180 && packet->temperature>-20 && packet->temperature<180) {
                    TPMSPacket lastPacket = _packetLog->getSample(0);
                    uint32_t timeDiff = packet->timeStamp - lastPacket.timeStamp;

                    if (timeDiff<duplicateTime && packetsEqual(packet, &lastPacket)) {
                        lastPacket.duplicateCount++;
                        _packetLog->replaceSample(0, lastPacket);
                    }
                    else {
                        _packetLog->addSample(*packet);
                        result = true;
                    }
                    lastPacketRecv = 0;
                }
            }
            #ifdef PACKET_DEBUG
            else {
                TPMSPacket lastPacket = _packetLog->getSample(0);
                packet->timeStamp = millis();
                packet->rssi = radio.getRSSI(true);
                packet->error = true;

                for (auto i=0; i<7; i++) {
                    packet->bytes[i] = newPacket[i+1];
                }

                if (lastPacket.error) {
                    packet->duplicateCount = lastPacket.duplicateCount + 1;
                    _packetLog->replaceSample(0, *packet);
                }
                else {
                    packet->duplicateCount = 1;
                    _packetLog->addSample(*packet);
                }

            }
            #endif
        }
        else {
            Serial.printf("Failed to read data, code = %d.\n", state);
            
            // If we're getting consistent read failures, the radio might be in a bad state
            consecutiveFailures++;
            
            if (consecutiveFailures > 10) {
                Serial.println("Too many consecutive read failures - resetting radio");
                _beeper.beep(200, false);
                begin(); // Reset radio
                consecutiveFailures = 0;
            }
        }

        // Always restart receive mode after processing
        int16_t restartState = radio.startReceive();
        if (restartState != RADIOLIB_ERR_NONE) {
            Serial.printf("Failed to restart receive mode: %d\n", restartState);
            // This is a serious problem - force a reset
            begin();
        }
        
        yield();
    }

    // Check for radio health issues more frequently
    resetRadioIfNeeded();
    
    if (lastPacketRecv > radioResetInterval) {
        Serial.printf("Reset packet receiver (timeout after %d ms).\n", (uint32_t)lastPacketRecv);
        _beeper.beep(500, false);
        begin(); // reset radio

        TPMSPacket resetPacket;

        resetPacket.id = 0;
        resetPacket.timeStamp = millis();
        resetPacket.pressure = radioResetValue;
        resetPacket.timeSincePacket = lastRecv;
        resetPacket.error = false;
        _packetLog->addSample(resetPacket);
        _tireHandler.adjustForRadioReset();
    }

    return result;
}

bool PacketMonitor::isRadioHealthy() {
    // Try to read a register to see if the radio is responsive
    // This is a simple test - if we can't read registers, the radio is definitely not working
    int16_t state = radio.getChipVersion();
    if (state < 0) {
        Serial.printf("Radio not responding to register reads: %d\n", state);
        return false;
    }
    
    // Check if we can read RSSI (another indicator of radio health)
    float rssi = radio.getRSSI();
    if (rssi == 0) {
        // RSSI of exactly 0 might indicate a problem, but not always
        Serial.printf("Radio RSSI reads as 0 (potential issue)\n");
    }
    
    return true;
}

void PacketMonitor::resetRadioIfNeeded() {
    static elapsedMillis healthCheckTimer;
    
    // Check radio health every 60 seconds
    if (healthCheckTimer > 60000) {
        if (!isRadioHealthy()) {
            Serial.println("Radio health check failed - resetting");
            _beeper.beep(300, false);
            begin(); // Reset radio
            
            // Log the reset
            TPMSPacket resetPacket;
            resetPacket.id = 0;
            resetPacket.timeStamp = millis();
            resetPacket.pressure = radioResetValue;
            resetPacket.timeSincePacket = lastRecv;
            resetPacket.error = false;
            _packetLog->addSample(resetPacket);
            _tireHandler.adjustForRadioReset();
        }
        healthCheckTimer = 0;
    }
}

PacketMonitor _packetMonitor;
