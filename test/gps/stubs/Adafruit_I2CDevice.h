#pragma once
#include "Arduino.h"
#include <cstdlib>

// Only RTClib's DateTime and TimeSpan are used. A hardware RTC access is a bug.
class Adafruit_I2CDevice {
public:
    void read(uint8_t*, size_t) { std::abort(); }
    void write(const uint8_t*, size_t) { std::abort(); }
};
