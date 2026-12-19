#pragma once

// Exercise the firmware and RadioLib's SX1278 driver with a virtual clock and SPI FIFO.
// Only the register behavior used by this receiver is modeled. Run with run.sh.
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <deque>
#include <RadioLib.h>

struct SimRadio : RadioLibHal {
    SimRadio() : RadioLibHal(0, 1, 0, 1, 1, 2) {}

    uint8_t reg[128]{};
    std::deque<uint8_t> fifo;
    uint64_t us = 0;
    unsigned transfers = 0, wireBytes = 0, flushes = 0;
    unsigned resets = 0, modeWrites = 0, fifoReads = 0;
    void (*interrupt)() = nullptr;
    void (*afterDrain)() = nullptr;
    bool armed = false, drained = false, dataBit = false;
    bool disconnected = false, refuseRx = false;

    bool listening() const { return (reg[0x01] & 0xE7) == 0x25; } // OOK + RX
    void pinMode(uint32_t, uint32_t) override {}
    void digitalWrite(uint32_t pin, uint32_t value) override {
        if (pin != 14 || !value) return;
        ++resets;
        memset(reg, 0, sizeof(reg));
        reg[0x01] = 1;       // standby
        reg[0x42] = 0x12;    // SX1278 version
        reg[0x11] = 142;     // -71 dBm
        reg[0x0D] = 0x0E;    // AGC enabled, AFC off
        reg[0x14] = 0x28;    // bit synchronizer and OOK peak threshold
        reg[0x27] = 0x93;    // auto-restart with PLL lock, four-byte sync
        reg[0x3F] = 0x40;    // empty FIFO
        armed = drained = false;
        fifo.clear();
    }
    uint32_t digitalRead(uint32_t pin) override {
        if (pin == 34) return dataBit;
        return pin == 26 && (reg[0x3F] & 4);
    }
    void attachInterrupt(uint32_t pin, void (*callback)(), uint32_t mode) override {
        assert(pin == 26 && mode == GpioInterruptRising && !interrupt);
        interrupt = callback;
    }
    void detachInterrupt(uint32_t pin) override { assert(pin == 26); interrupt = nullptr; }
    void delay(RadioLibTime_t ms) override { us += ms * 1000ULL; }
    void delayMicroseconds(RadioLibTime_t delta) override { us += delta; }
    RadioLibTime_t millis() override { return us / 1000; }
    RadioLibTime_t micros() override { return us++; }
    long pulseIn(uint32_t, uint32_t, RadioLibTime_t) override { return 0; }
    void spiBegin() override {}
    void spiEnd() override {}
    void spiBeginTransaction() override {}
    void spiEndTransaction() override {
        if (!drained) return;
        drained = false;
        if (afterDrain) afterDrain();
    }

    void spiTransfer(uint8_t* out, size_t len, uint8_t* in) override {
        ++transfers;
        wireBytes += len;
        us += len;
        memset(in, 0, len);
        if (disconnected) return;
        bool write = out[0] & 0x80;
        uint8_t addr = out[0] & 0x7F;
        if (!addr) ++fifoReads;
        for (size_t i = 1; i < len; ++i) {
            if (!addr) {
                assert(!write && !fifo.empty());
                in[i] = fifo.front();
                fifo.pop_front();
                if (fifo.empty()) {
                    reg[0x3F] = 0x40;
                    // Model the restart decision, without RF acquisition or PLL timing.
                    const unsigned restart = reg[0x27] >> 6;
                    armed = listening() && (restart == 1 || restart == 2);
                    drained = true;
                }
                continue;
            }
            if (!write) {
                in[i] = reg[addr];
            } else if (addr == 0x3F) {
                if (out[i] & 0x10) { // writing FifoOverrun flushes the FIFO
                    ++flushes;
                    fifo.clear();
                    reg[addr] = 0x40;
                }
            } else if (addr == 0x01) {
                ++modeWrites;
                if (!refuseRx || (out[i] & 7) != 5) reg[addr] = out[i];
                armed = listening();
            } else if (addr != 0x3E) {
                reg[addr] = out[i];
            }
            ++addr;
        }
    }

    void inject(bool signal = true) {
        // Example capture from reference/tst_tpms.
        const uint8_t sample[] = {0xE5, 0x56, 0x3E, 0xD9, 0x2C, 0x4B, 0, 1};
        injectFrame(sample, signal);
    }

    void injectFrame(const uint8_t (&sample)[8], bool signal = true) {
        assert(listening() && armed && fifo.empty() && interrupt);
        armed = false;
        assert(reg[0x28] == 0xA9 && reg[0x32] == 16); // sync and length
        assert(!(reg[0x30] & 0x90) && !(reg[0x40] & 0xC0)); // fixed, no CRC, DIO0 PayloadReady
        // The last 01 in the sync word already encodes checksum bit 7.
        assert(sample[0] & 0x80);
        fifo.resize(16);
        for (int bit = 1; bit < 64; ++bit) {
            bool one = sample[bit / 8] & (0x80 >> (bit % 8));
            fifo[(bit - 1) / 4] |= (one ? 1 : 2) << (6 - 2 * ((bit - 1) % 4));
        }
        reg[0x3F] = 4;
        if (signal) interrupt();
    }
} chip;

// Supply the Arduino-facing constructor using RadioLib's generic HAL.
namespace firmware {
using byte = uint8_t;
using std::min;
#define IRAM_ATTR
struct Module : ::Module {
    Module(int cs, int irq, int reset, int gpio) : ::Module(&chip, cs, irq, reset, gpio) {}
};
uint32_t millis() { return chip.millis(); }
uint32_t micros() { return chip.micros(); }
int digitalRead(int pin) { return chip.digitalRead(pin); }
long random(long low, long high) { return (low + high) / 2; }
struct {
    void println(const char*) {}
    void printf(const char*, ...) {}
} Serial;
struct {
    void beep(uint32_t, bool) {}
    void setMute(bool) {}
    bool muted() { return false; }
} _beeper;
class Adafruit_GFX;
class String;

#include "packets.cpp"
}

using firmware::_packetMonitor;
firmware::TPMSPacket packet{};
bool poll(unsigned ms = 0) {
    chip.delay(ms);
    return _packetMonitor.getPacket(&packet);
}
