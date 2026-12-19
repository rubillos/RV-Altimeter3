// Feed decoded RF packets through the real preference, wheel and dashboard code.
#include "simulation.h"
#include <map>
#include <string>
#include <vector>

namespace firmware {
class String : public std::string {
public:
    using std::string::string;
    String(float v, int digits) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.*f", digits, v);
        assign(buf);
    }
};

struct Preferences {
    std::map<std::string, std::vector<uint8_t>> blobs;
    std::map<std::string, double> settings;
    void begin(const char*, bool) {}
    void clear() { settings.clear(); blobs.clear(); }
    bool isKey(const char* key) { return blobs.count(key); }
    void remove(const char* key) { blobs.erase(key); }
    size_t getBytes(const char* key, void* dest, size_t len) {
        if (!isKey(key) || blobs.at(key).size() > len) return 0;
        const auto& v = blobs.at(key);
        memcpy(dest, v.data(), v.size());
        return v.size();
    }
    size_t putBytes(const char* key, const void* src, size_t len) {
        auto p = static_cast<const uint8_t*>(src);
        blobs[key].assign(p, p+len);
        return len;
    }
    uint32_t getUInt(const char* k) { return settings[k]; }
    uint32_t getULong(const char* k, uint32_t d) { return settings.count(k) ? settings[k] : d; }
    float getFloat(const char* k, float d) { return settings.count(k) ? settings[k] : d; }
    bool getBool(const char* k, bool d) { return settings.count(k) ? settings[k] : d; }
    void putUInt(const char* k, uint32_t v) { settings[k] = v; }
    void putULong(const char* k, uint32_t v) { settings[k] = v; }
    void putFloat(const char* k, float v) { settings[k] = v; }
    void putBool(const char* k, bool v) { settings[k] = v; }
};

struct tsPoint_t { int x, y; };
struct tsMatrix_t { int Divider; };
struct {
    void setTouchMatrix(tsMatrix_t*) {}
    bool displayReady() { return true; }
} _touchScreen;
struct {
    void setFakeGPS(bool) {}
    void setKPHMode(bool) {}
    bool fakeGPS() { return false; }
    bool isKPHMode() { return false; }
} _gps;
bool screenCanDim() { return true; }
void setScreenCanDim(bool) {}

#include "prefs.cpp"
#include "tires.cpp"

constexpr int FreeSansBold9pt7b=9, FreeSansBold14pt7b=14, FreeSansBold24pt7bCustom=24, FreeSansBold30pt7b=30;
constexpr int Tire2_png=0, RA8875_WHITE=0xFFFF;
struct Display {
    void fillRect(int,int,int,int,int) {}
    void fillRoundRect(int,int,int,int,int,int) {}
} _display;
struct Canvas {
    int x, y, color;
    std::map<std::string, int> labels;
    void setOffset(int x0, int y0) { x=x0; y=y0; }
    void setTextColor(int c) { color=c; }
    void setFont(const int*) {}
    void drawCenteredText(String s, int, int) { if (x == 272 && y < 380) labels[s] = color; }
    void draw(Display&, int w, int h) { assert(w <= cellWidth && h <= cellHeight); }
} _displayBuffer8;
int outline = 0;
void drawPNG83(int, size_t, Canvas*, int x, int y, int color) {
    if (x == 272 && y == 300) outline = color;
}

#include "tireDisplay.cpp"
}

int main() {
    using namespace firmware;
    auto& tires = _tireHandler;
    auto& nvs = _preferences;
    nvs.settings = {{"version", 4}, {"id0", 0x563ED9}, {"id1", 0x563ED9}, {"fakePackets", 1},
                    {"tirePress0", 115}, {"tireTemp0", -4}};
    _packetMonitor.begin();
    _prefs.readPrefs();
    tires.restoreSavedTireData();
    assert(!_packetMonitor.fakePackets());
    assert(tires.pressureStringForSensor(0) == "--" && tires.idForSensor(0) == 0x563ED9);
    assert(tires.stateForSensor(1) == TireState::Unpaired && !tires.idForSensor(1));
    assert(!tires.setSensorID(1, 0x563ED9) && !tires.setSensorID(1, 0));
    assert(!tires.setSensorID(6, 1) && !tires.setSensorID(0, 0x1000000));

    auto receive = [&](const uint8_t (&frame)[8]) {
        chip.injectFrame(frame);
        assert(poll(3000) && !packet.simulated);
        tires.recordPacket(packet);
        _displayBuffer8.labels.clear();
        tires.drawTires();
    };
    auto& labels = _displayBuffer8.labels;
    receive({0xB8,0x56,0x3E,0xD9,0,0x4B,0,0});
    assert(labels.at("0") == RED8 && outline == RED8);
    receive({0xC6,0x56,0x3E,0xD9,0x0C,0x4B,0,2});
    assert(labels.at("190") == RED8 && outline == RED8);
    receive({0xF5,0x56,0x3E,0xD9,0x2C,0x4B,0x10,1});
    assert(labels.at("LEAK") == RED8 && labels.at("109") == RED8 && outline == RED8);
    receive({0x85,0x56,0x3E,0xD9,0x2C,0x4B,0x20,1});
    assert(labels.at("LOW BAT") == DARKORANGE8 && outline == DARKORANGE8);
    receive({0x95,0x56,0x3E,0xD9,0x2C,0x4B,0x30,1});
    assert(labels.at("LEAK+BAT") == RED8);
    assert(validTireMeasurement(198, -40) && !validTireMeasurement(199, -40));
    assert(!validTireMeasurement(110, -41) && !validTireMeasurement(110, 180));
    tires.showTemperature();
    receive({0xB8,0x56,0x3E,0xD9,0x2C,0x1E,0,1});
    assert(labels.at("-4~") == LIGHTBLUE8 && outline == WHITE8);

    auto live = packet;
    auto demo = packet;
    demo.simulated = true;
    demo.pressure = 88;
    tires.recordPacket(demo);
    assert(!tires.isSimulated(0) && tires.pressureStringForSensor(0) == "109psi");
    assert(tires.setSensorID(0, live.id) && tires.stateForSensor(0) == TireState::Current);
    chip.delay(300000);
    tires.checkSensorData(true);
    assert(nvs.isKey("tire0"));
    tires.restoreSavedTireData();
    assert(tires.stateForSensor(0) == TireState::Stale);
    assert(tires.temperatureStringForSensor(0) == "-4~" && tires.temperatureColorForSensor(0) == DARK_GRAY8);
    tires.recordPacket(demo);
    tires.drawTires();
    assert(tires.isSimulated(0) && labels.at("SIM") == MAGENTA8);
    chip.delay(300000);
    tires.checkSensorData(true);
    tires.clearSimulated();
    assert(tires.pressureStringForSensor(0) == "109psi");
    tires.restoreSavedTireData();
    assert(tires.pressureStringForSensor(0) == "109psi");
    auto saved = nvs.blobs.at("tire0");
    assert(tires.setSensorID(0, 0xABCDEF) && !nvs.isKey("tire0"));
    nvs.blobs["tire0"] = saved; // interrupted write or old cache
    tires.restoreSavedTireData();
    assert(tires.stateForSensor(0) == TireState::Awaiting);
    demo.id = 0xABCDEF;
    chip.delay(sensorTimeout);
    tires.recordPacket(demo);
    tires.checkSensorData(true);
    tires.recordPacket(demo);
    assert(tires.pressureStringForSensor(0) == "??" && !nvs.isKey("tire0"));

    // Inclusive alarm limits, no sign-based state, and a parked timeout across rollover.
    chip.us = (uint64_t(UINT32_MAX) - 1000) * 1000;
    live.id = demo.id;
    live.timeStamp = firmware::millis();
    for (float pressure : {80, 85, 90, 115, 120}) {
        live.pressure = pressure;
        tires.recordPacket(live);
        const int expected = pressure == 90 ? GREEN8 : (pressure == 85 || pressure == 115 ? ORANGE8 : RED8);
        assert(tires.pressureColorForSensor(0) == expected);
    }
    live.temperature = 140;
    live.pressure = 0;
    tires.recordPacket(live);
    assert(tires.temperatureColorForSensor(0) == RED8);
    chip.delay(sensorTimeout-1);
    tires.checkSensorData(true);
    assert(tires.stateForSensor(0) == TireState::Current);
    chip.delay(1);
    tires.checkSensorData(false);
    assert(tires.pressureColorForSensor(0) == DARK_GRAY8 && tires.pressureStringForSensor(0) == "0psi");
    tires.checkSensorData(true);
    assert(tires.stateForSensor(0) == TireState::TimedOut && !nvs.isKey("tire0"));
    live.timeStamp = 0;
    tires.recordPacket(live);
    tires.checkSensorData(true);
    assert(tires.stateForSensor(0) == TireState::Current);
}
