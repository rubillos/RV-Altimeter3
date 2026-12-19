// Run the project's RA8875 driver with a virtual WAIT pin and SPI device.
#include <cassert>
#include <cstdint>
#include <cstring>
#include <unistd.h>

using boolean = bool;
enum { LOW, HIGH, OUTPUT, SPI_BITORDER_MSBFIRST, SPI_MODE0 };
struct SPIClass {} SPI;
struct { void println(int) {} } Serial;
struct Adafruit_GFX { Adafruit_GFX(int, int) {} };

static uint32_t now;
static int busyReads, transactions;
static uint8_t response;
uint32_t millis() { return now++; }
int digitalRead(int) { return busyReads-- > 0 ? LOW : HIGH; }
void digitalWrite(int, int) {}
void pinMode(int, int) {}
void delay(int ms) { now += ms; }
void delayMicroseconds(int) {}

struct Adafruit_SPIDevice {
    Adafruit_SPIDevice(int, uint32_t, int, int, SPIClass*) {}
    bool begin() { return true; }
    void write(...) { ++transactions; }
    void write_then_read(const uint8_t*, size_t, uint8_t* out, size_t, int) {
        ++transactions;
        *out = response;
    }
    void transfer(uint8_t) { ++transactions; }
    void beginTransactionWithAssertingCS() {}
    void endTransactionWithDeassertingCS() {}
};

#include "Adafruit_RA8875.cpp"

static Adafruit_RA8875 panel(22, 32);
int main() {
    alarm(5);
    assert(!panel.begin(RA8875_800x480) && panel.faulted()); // no device
    response = 0x75;
    assert(panel.begin(RA8875_800x480));
    panel.setLayerMode(true);
    panel.setWaitPin(39);
    busyReads = 4;
    panel.waitUntilDone();
    assert(!panel.faulted());

    // A stuck WAIT signal across millis() rollover fails once and stops I/O.
    now = UINT32_MAX - 50;
    const uint32_t start = now;
    busyReads = 10000;
    panel.textWrite("stuck");
    assert(panel.faulted() && now - start >= 100 && now - start <= 102);
    int before = transactions;
    panel.fillScreen(0);
    panel.textWrite("suppressed");
    assert(transactions == before);

    busyReads = 0;
    assert(panel.begin(RA8875_800x480) && !panel.faulted());
    before = transactions;
    panel.setLayerMode(true);
    assert(transactions > before); // Hardware reset must invalidate the cache.
    panel.setWaitPin(255);
    response = 0;
    assert(panel.waitPoll(RA8875_DCR, 0x80));
    response = 0x80;
    assert(!panel.waitPoll(RA8875_DCR, 0x80) && panel.faulted());
}
