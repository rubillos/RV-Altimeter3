#include <cassert>
#include <cstdint>
#include <cstddef>
#include <initializer_list>
#include <unistd.h>

#define IRAM_ATTR
#define ATOMIC() if (true)
enum { HSPI, INPUT_PULLUP, FALLING, RA8875_800x480, RA8875_PWM_CLK_DIV1024,
       RA8875_BLACK, RA8875_WHITE, RA8875_GREEN, RA8875_YELLOW };
static uint32_t now;
uint32_t millis() { return now; }
void delay(uint32_t ms) { now += ms; }
void pinMode(int, int) {}
static void (*interruptHandler)();
void attachInterrupt(int, void (*handler)(), int) { interruptHandler = handler; }
void detachInterrupt(int) { interruptHandler = nullptr; }
struct { void println(...) {} void printf(...) {} } Serial;
struct { void beep(int) {} } _beeper;
struct SPIClass { SPIClass(int) {} void begin(...) {} };
struct String;
struct Adafruit_GFX;
struct tsPoint_t { int32_t x, y; };
struct tsMatrix_t { int32_t An, Bn, Cn, Dn, En, Fn, Divider; };
struct Adafruit_RA8875 {
    bool connected = false, fault = false;
    tsPoint_t raw{};
    int reads = 0;
    Adafruit_RA8875(int, int) {}
    bool begin(int, SPIClass*) { fault = !connected; return connected; }
    bool faulted() const { return fault; }
    bool touchRead(uint16_t* x, uint16_t* y) {
        ++reads;
        *x = raw.x;
        *y = raw.y;
        return !fault;
    }
    int width() { return 800; }
    int height() { return 480; }
    void setWaitPin(int) {}
    void setLayerMode(bool) {}
    void graphicsMode() {}
    void fillScreen(int) {}
    void displayOn(bool) {}
    void GPIOX(bool) {}
    void PWM1config(bool, int) {}
    void PWM1out(int) {}
    void touchEnable(bool) {}
    void fillCircle(int, int, int, int) {}
    void textMode() {}
    void textEnlarge(int) {}
    void textSetCursor(int, int) {}
    void textColor(int, int) {}
    void textWrite(const char*) {}
    void textTransparent(int) {}
};
struct RA8875_Buffer8 {
    RA8875_Buffer8(int, int, int, int) {}
    void setTextSize(int) {}
    void setTextWrap(bool) {}
};
struct ButtonScheme { int fg, bg, border, x, y; };
struct Label { Label(int, int, int, int, const char*, ButtonScheme) {} void draw() {} };
struct Button {
    int draws = 0;
    void draw(bool, bool) { ++draws; }
    bool hitTest(tsPoint_t p) { return p.x >= 700 && p.y >= 408 && p.y < 466; }
} buttonBack, buttonDone;

#include "touchscreen.cpp"

void touch(tsPoint_t p) {
    delay(defaultTouchDelay + 1);
    _display.raw = p;
    assert(interruptHandler);
    interruptHandler();
}

// Only deliver the next event when calibration services the radio and GPS.
static const char* events;
static int updates;
void systemUpdate() {
    assert(++updates < 100 && "Calibration did not return");
    if (!events || !*events || _touchScreen.touchReady()) return;
    switch (*events++) {
        case '1': touch({50, 50}); break;
        case '2': touch({250, 450}); break;
        case '3': touch({450, 250}); break;
        case 'B': touch({50, 450}); break;
        case 'D': touch({450, 450}); break;
        case '!': _display.fault = true; break;
    }
}

void initialize() {
    assert(_touchScreen.startDisplay(true));
    _touchScreen.beginTouch();
    assert(_touchScreen.displayReady() && !_touchScreen.touchReady());
}

int main() {
    alarm(5); // Catch a reintroduced infinite wait, including during startup.
    assert(!_touchScreen.startDisplay(true) && !_touchScreen.displayReady());
    _display.connected = true;
    initialize();

    tsPoint_t p{};
    touch({120, 120});
    assert(_touchScreen.touchReady());
    assert(!_touchScreen.screenTouch(&p));
    assert(!_touchScreen.touchReady() && _display.reads == 1);
    assert(!_touchScreen.screenTouch(&p) && _display.reads == 1);

    tsMatrix_t matrix{};
    events = "B123D";
    assert(_touchScreen.runCalibration(&matrix) && !*events);
    assert(matrix.Divider && !buttonBack.draws && buttonDone.draws);
    _touchScreen.setTouchMatrix(&matrix);

    events = "1B";
    assert(!_touchScreen.runCalibration(&matrix) && !*events && buttonBack.draws);
    touch({250, 250});
    assert(_touchScreen.screenTouch(&p) && p.x == 400 && p.y == 240);

    for (const char* fault : {"1!", "123!"}) {
        events = fault;
        tsMatrix_t candidate = matrix;
        assert(!_touchScreen.runCalibration(&candidate) && !*events);
        assert(!_touchScreen.displayReady());
        initialize();
        touch({250, 250});
        assert(_touchScreen.screenTouch(&p) && p.x == 400 && p.y == 240);
    }
}
