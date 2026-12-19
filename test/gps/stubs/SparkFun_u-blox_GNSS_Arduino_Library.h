#pragma once

#include <Arduino.h>
#include <cassert>

constexpr uint8_t COM_TYPE_UBX = 1;
constexpr uint8_t DYN_MODEL_AUTOMOTIVE = 4;

// Only the fields used by the dashboard. Like SparkFun's automatic PVT mode,
// a queued report remains available until the application consumes it.
struct UBX_NAV_PVT_data_t {
    uint32_t iTOW;
    uint16_t year;
    uint8_t month, day, hour, min, sec, fixType, numSV;
    struct { struct { bool validDate, validTime; } bits; } valid;
    struct { struct { bool gnssFixOK; } bits; } flags;
    struct { struct { bool invalidLlh; } bits; } flags3;
    int32_t lat, lon, hMSL, gSpeed, headMot;
};

struct SFE_UBLOX_GNSS {
    inline static bool connected = true, autoOK = true, unread = false;
    inline static unsigned attempts = 0, polls = 0;
    bool automatic = false;
    struct Packet { UBX_NAV_PVT_data_t data; };
    inline static Packet packet{};
    Packet *packetUBXNAVPVT = &packet;

    bool begin(TwoWire&, uint8_t address, uint16_t wait) {
        ++attempts;
        assert(address == 0x42 && wait <= 250);
        return connected;
    }
    bool setNavigationFrequency(uint8_t rate, uint16_t) { return rate == 4; }
    void setI2CpollingWait(uint8_t) {}
    bool setI2COutput(uint8_t type, uint16_t) { return type == COM_TYPE_UBX; }
    bool setDynamicModel(uint8_t mode, uint16_t) { return mode == DYN_MODEL_AUTOMOTIVE; }
    bool setAutoPVT(bool enabled, bool implicit, uint16_t) {
        automatic = enabled && implicit && autoOK;
        return automatic;
    }
    void assumeAutoPVT(bool enabled) { automatic = enabled; }
    bool getPVT(uint16_t wait) {
        ++polls;
        assert(wait == (automatic ? 0 : 100));
        return connected && unread;
    }
    void flushPVT() { unread = false; }
    bool powerSaveMode(bool, uint16_t) { return true; }
};
