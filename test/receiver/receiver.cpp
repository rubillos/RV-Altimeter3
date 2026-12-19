#include "simulation.h"

// Exercise every possible seven-byte sum, including sums below 0x80 that the
// 0xA9 sync pattern cannot deliver at the expected Manchester alignment.
void checkChecksumRange() {
    for (int sum = 0; sum <= 7 * 255; ++sum) {
        uint8_t frame[8] = {0xA5}; // checksum byte must not contribute to the sum
        int remaining = sum;
        for (size_t i = 1; i < sizeof(frame); ++i) {
            frame[i] = std::min(remaining, 255);
            remaining -= frame[i];
        }
        const int expected = sum < 128 ? sum : 128 + sum % 128;
        assert(firmware::tpmsChecksum(frame) == expected);
    }
}

int main() {
    checkChecksumRange();
    _packetMonitor.begin();
    auto log = _packetMonitor.packetLog();
    chip.inject();
    assert(poll() && packet.id == 0x563ED9 && packet.temperature == 77);
    assert(packet.pressure > 108 && packet.pressure < 109 && packet.rssi == -71);

    unsigned writes = chip.modeWrites;
    assert(!poll(61000) && chip.listening() && writes == chip.modeWrites);
    chip.inject(false);
    assert(poll(100) && chip.fifoReads == 2); // missed interrupt
    chip.interrupt();
    chip.interrupt();
    assert(!poll() && chip.fifoReads == 2);  // stale edges
    chip.inject();
    assert(!poll(150) && log->getSample(0).duplicateCount == 2);

    // Synthetic frames straddling the carry boundary. A sum of 0x80 must keep bit 7.
    const uint8_t boundaries[][8] = {
        {0x80, 1, 2, 3, 0x2F, 0x4A, 0, 1}, // 0x080
        {0xFF, 1, 2, 3, 0xAE, 0x4A, 0, 1}, // 0x0FF
        {0x80, 1, 2, 3, 0xAF, 0x4A, 0, 1}, // 0x100
    };
    for (const auto& frame : boundaries) {
        chip.injectFrame(frame);
        assert(poll() && packet.id == 0x010203 && !packet.error);
    }

    // EezTire capture from https://github.com/merbanan/rtl_433/issues/2657
    // The bytes sum to 0x239. Plain modulo 256 would expect 0x39.
    uint8_t captured[] = {0xB9, 0x93, 0x43, 0x2A, 0xF0, 0x49, 0, 0};
    chip.injectFrame(captured);
    assert(poll() && packet.id == 0x93432A);
    captured[7] = 1; // keep the old checksum while changing the high pressure byte
    chip.injectFrame(captured);
    assert(!poll() && chip.listening());

    for (int symbol = 0; symbol < 63; ++symbol) {
        for (int invalid : {0, 3}) {
            chip.inject();
            int shift = 6 - 2 * (symbol % 4);
            auto& b = chip.fifo[symbol / 4];
            b = (b & ~(3 << shift)) | (invalid << shift);
            assert(!poll(20) && chip.listening());
        }
    }
    chip.inject();
    chip.fifo[0] ^= 0xC0; // valid Manchester pair, damaged checksum
    assert(!poll(3000) && chip.listening());
#ifdef PACKET_DEBUG
    assert(log->getSample(0).error && !log->getSample(0).id);
#endif

    chip.reg[0x3F] = 0x10; // overrun
    assert(!poll(100) && chip.reg[0x3F] == 0x40 && chip.listening());
    chip.reg[1] = 0x21; // unexpected standby
    assert(!poll(61000) && chip.listening());
    chip.inject();
    assert(poll());
    unsigned resets = chip.resets;
    assert(!poll(300000) && chip.listening() && chip.resets == resets + 1);
    auto entry = log->getSample(0);
    assert(entry.pressure == firmware::radioResetValue && entry.timeSincePacket >= 300000);

    chip.disconnected = true;
    assert(!poll(61000) && !chip.interrupt);
    resets = chip.resets;
    assert(!poll(1000) && chip.resets == resets);
    chip.disconnected = false;
    assert(!poll(5000) && chip.listening());
    chip.refuseRx = true;
    chip.inject();
    assert(poll() && !chip.interrupt); // keep the good frame even if rearming fails
    chip.refuseRx = false;
    assert(!poll(5000) && chip.listening());

    // 2.5 hours, 225 dropped interrupts, 300 repeats, and multiple log wraps.
    resets = chip.resets;
    for (int i = 0; i < 900; ++i) {
        chip.inject(i % 4 != 0);
        assert(poll(10000) && packet.id == 0x563ED9 && chip.listening());
        if (i % 3 == 0) {
            chip.inject();
            assert(!poll(250) && log->getSample(0).duplicateCount == 2);
        }
    }
    assert(chip.resets == resets && log->length() == 100);
    _packetMonitor.setFakePackets(true);
    chip.inject();
    assert(poll(5000) && packet.id == 0x563ED9 && !packet.simulated);
    assert(poll() && packet.id == 0xA2AF7F && !packet.error && packet.simulated);
    auto real = packet;
    real.simulated = false;
    assert(!firmware::packetsEqual(&packet, &real));
}
