// Exercise the real touch loop, hit testing, button rendering and pairing callbacks.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
using std::max;
using std::min;
template<class T, size_t N> constexpr size_t countof(T (&)[N]) { return N; }

// Count live allocations across menu visits even on hosts without LeakSanitizer.
static int allocations;
void* operator new(size_t size) {
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    ++allocations;
    return p;
}
void operator delete(void* p) noexcept {
    if (p) --allocations;
    std::free(p);
}
void operator delete(void* p, size_t) noexcept { ::operator delete(p); }

struct String : std::string {
    using std::string::string;
    String(char c) : std::string(1, c) {}
    String(const std::string& s) : std::string(s) {}
    String substring(size_t start, size_t end) const { return substr(start, end - start); }
};

static uint32_t now;
uint32_t millis() { return now; }
uint32_t micros() { return now * 1000; }
void systemUpdate() { now += 10; }
#include "elapsedMillis.h"

enum { RA8875_BLACK, RA8875_WHITE, RA8875_GREEN, RA8875_RED, RA8875_ORANGE, RA8875_YELLOW };
struct {
    int width() { return 800; }
    int height() { return 480; }
    void drawRect(...) {}
    void fillRect(...) {}
    void fillScreen(...) {}
    void textTransparent(...) {}
} _display;
struct {
    int slashes = 0;
    void drawThickLine(...) { ++slashes; }
    void drawInAltLayer() {}
    void switchToAltLayer() {}
} _dataDisplay;
struct {
    bool duplicateShown = false;
    int widthOfString(String s, int scale) { return s.length() * 8 * scale; }
    void drawString(const String& text, ...) { if (text == "Already paired") duplicateShown = true; }
} _textManager;
struct { void beep(int) {} } _beeper;
struct { void writePrefs() {} } _prefs;
constexpr int numTires = 6;
struct { uint32_t sensorIDs[numTires]{}; } _prefData;
struct {
    int writes = 0;
    const char* tireName(int) { return "Front"; }
    uint32_t idForSensor(int index) { return _prefData.sensorIDs[index]; }
    int indexOfSensor(uint32_t id) {
        for (int i = 0; i < numTires; ++i) if (_prefData.sensorIDs[i] == id) return i;
        return -1;
    }
    bool setSensorID(int index, uint32_t id) {
        ++writes;
        _prefData.sensorIDs[index] = id;
        return true;
    }
} _tireHandler;
struct TPMSPacket { uint32_t timeStamp, id; bool error, simulated; };
struct PacketBuff {
    TPMSPacket sample{};
    int length() { return sample.id != 0; }
    TPMSPacket getSample(int) { return sample; }
} packets;
struct { PacketBuff* packetLog() { return &packets; } } _packetMonitor;

struct tsPoint_t { int x, y; };
struct {
    const char* keys;
    bool displayReady() { return true; }
    void touchRefresh() {}
    void allowNextRepeat() {}
    bool screenTouch(tsPoint_t* pt) {
        assert(*keys && "Menu failed to exit");
        char key = *keys++;
        switch (key) {
            case '<': *pt = {40, 435}; break;    // Back
            case 'P': *pt = {700, 435}; break;   // Pair Sensor
            case 'X': *pt = {50, 100}; break;    // Clear
            case '-': *pt = {380, 100}; break;   // Backspace
            case 'R': *pt = {600, 170}; break;   // First recent sensor
            case '!': case '+':
                packets.sample = {now, 0x010203, false, key == '!'};
                now += 250; // Let the next periodic refresh pick up this report.
                return false;
            default:
                int digit = key <= '9' ? key - '0' : key - 'A' + 10;
                *pt = {70 + (digit % 4) * 100, 178 + (digit / 4) * 60};
        }
        return true;
    }
} _touchScreen;

#include "button.cpp"
#include "menu.cpp"
ButtonScheme headerScheme{RA8875_WHITE, RA8875_BLACK, RA8875_WHITE, 3, 3};
Button buttonBack(0, 408, -30, 58, "Back", headerScheme);
#include "pairMenu.cpp"

void visit(int index, const char* keys) {
    _touchScreen.keys = keys;
    runPairMenu(index);
    assert(!*_touchScreen.keys && "Menu exited early");
}

int main() {
    buttonBack.touchFunc = [](Menu* menu, Button*) { menu->goBack(); return false; };
    SlashButton toggle(5, 10, 50, 40, "Test", headerScheme, true);
    toggle.draw();
    assert(_dataDisplay.slashes == 0);
    toggle.setState(false);
    toggle.draw();
    assert(_dataDisplay.slashes == 1);
    toggle.hide();
    toggle.draw();
    assert(_dataDisplay.slashes == 1 && !toggle.hitTest({25, 20}));

    visit(0, "A1B2C3P");
    assert(_prefData.sensorIDs[0] == 0xA1B2C3 && _tireHandler.writes == 1);
    visit(1, "123456<");     // Back after a successful pair
    visit(0, "X987654<");    // Cancel a replacement
    visit(1, "A1B2C3P<");    // Duplicate stays in the menu
    assert(_textManager.duplicateShown);
    visit(1, "123456-P<");   // Backspace disables Pair
    visit(1, "123456XP<");   // Clear also disables Pair
    visit(1, "!RP<");        // Simulated reports must not be selectable
    assert(_prefData.sensorIDs[0] == 0xA1B2C3 && _prefData.sensorIDs[1] == 0);
    assert(_tireHandler.writes == 1);
    visit(1, "+RP");
    assert(_prefData.sensorIDs[1] == 0x010203 && _tireHandler.writes == 2);

    int before = allocations;
    for (int i = 0; i < 100; ++i) visit(0, "XABCDEF<");
    assert(allocations == before && _tireHandler.writes == 2);
}
