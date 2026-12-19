#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

// TimeLib checks this guard before declaring its fallback time_t.
#ifndef __time_t_defined
#define __time_t_defined
#endif

using std::max;
using std::min;
using std::isfinite;
using std::isnan;
using String = std::string;
using byte = uint8_t;

extern uint32_t testMillis;
inline uint32_t millis() { return testMillis; }
inline uint32_t micros() { return testMillis * 1000; }
inline void delay(uint32_t ms) { testMillis += ms; }

struct TwoWire {};
inline TwoWire Wire;
struct TestSerial {
    void println(const char*) {}
    void printf(const char*, ...) {}
};
inline TestSerial Serial;

// RTClib reads its calendar tables from program memory on Arduino.
class __FlashStringHelper;
#define PROGMEM
#define memcpy_P std::memcpy
#define pgm_read_byte(addr) (*(const unsigned char*)(addr))
