// Compare receive operations with identical flags, RSSI reads and input.
// The alternatives are host experiments only. No RF timing is simulated.
#include "simulation.h"

enum class Path { Firmware, ReadData, Fifo };

void startReceiver(uint8_t restart) {
    _packetMonitor.begin();
    // RadioLib selects 0x55 preamble polarity and enables one-byte sync.
    assert(chip.reg[0x27] == 0xB0);
    if (restart != RADIOLIB_SX127X_AUTO_RESTART_RX_MODE_PLL) {
        assert(firmware::radio.standby() == RADIOLIB_ERR_NONE);
        assert(firmware::radioModule.SPIsetRegValue(
            RADIOLIB_SX127X_REG_SYNC_CONFIG, restart, 7, 6) == RADIOLIB_ERR_NONE);
        assert(firmware::radio.startReceive() == RADIOLIB_ERR_NONE);
    }
    assert(chip.reg[0x27] == (restart | 0x30));
    chip.delay(3000); // outside the duplicate window
}

void readSample(Path path) {
    if (path == Path::Firmware) {
        assert(poll() && packet.id == 0x563ED9 && packet.rssi == -71);
        return;
    }

    auto& radio = firmware::radio;
    const uint8_t flags = radio.getIrqFlags() >> 8;
    assert(flags & RADIOLIB_SX127X_FLAG_PAYLOAD_READY);
    assert(!(flags & (RADIOLIB_SX127X_FLAG_FIFO_EMPTY | RADIOLIB_SX127X_FLAG_FIFO_OVERRUN)));
    assert(radio.getRSSI(true, true) == -71);
    uint8_t raw[16], decoded[8];
    if (path == Path::ReadData) {
        assert(radio.readData(raw, sizeof(raw)) == RADIOLIB_ERR_NONE);
    } else {
        firmware::radioModule.SPIreadRegisterBurst(RADIOLIB_SX127X_REG_FIFO, sizeof(raw), raw);
    }
    assert(firmware::decodeManchester(raw, decoded));
    assert(firmware::tpmsChecksum(decoded) == decoded[0]);
    assert(decoded[1] == 0x56 && decoded[2] == 0x3E && decoded[3] == 0xD9);
}

void compare(Path path, const char* label, uint8_t restart) {
    startReceiver(restart);
    chip.inject();
    const auto before = chip.transfers;
    const auto bytes = chip.wireBytes;
    const auto modes = chip.modeWrites;
    const auto flushes = chip.flushes;
    readSample(path);
    assert(chip.armed && chip.fifo.empty());
    std::printf("%s: %u SPI transfers, %u bytes, %u mode writes, %u FIFO clears\n",
                label, chip.transfers - before, chip.wireBytes - bytes,
                chip.modeWrites - modes, chip.flushes - flushes);

    // Force a long scheduling gap exactly between the read and any cleanup.
    // This probes the ordering hazard, not its frequency on the ESP32.
    chip.delay(3000);
    chip.inject();
    chip.afterDrain = [] {
        chip.delay(20);
        chip.inject();
    };
    readSample(path);
    chip.afterDrain = nullptr;
    const bool pending = chip.reg[0x3F] & RADIOLIB_SX127X_FLAG_PAYLOAD_READY;
    assert(pending == (path == Path::Fifo));
    std::printf("  Second frame during forced pause: %s\n", pending ? "pending" : "cleared");
    if (pending) {
        readSample(path);
        assert(chip.armed);
    }
    // A flush with an unread frame has no modeled rearm guarantee.
    assert(chip.fifo.empty());
}

void checkContinuousBuffer() {
    auto& radio = firmware::radio;
    _packetMonitor.begin();
    radio.clearPacketReceivedAction();
    assert(radio.setDirectSyncWord(0xA9, 8) == RADIOLIB_ERR_NONE);
    assert(radio.receiveDirect() == RADIOLIB_ERR_NONE);
    assert((chip.reg[0x31] & 0x40) == 0 && (chip.reg[0x0D] & 7) == 0);

    // Supply a sync byte, followed by the DCLK edges in a 200 ms menu delay.
    // Call the actual RadioLib bit handler once per edge, with no foreground reads.
    for (int i = 7; i >= 0; --i) {
        chip.dataBit = 0xA9 & (1 << i);
        radio.readBit(34);
    }
    for (int i = 1; i <= 3840; ++i) {
        chip.dataBit = i % 2;
        radio.readBit(34);
        if (i == 255 * 8) assert(radio.available() == 255);
        if (i == 256 * 8) assert(radio.available() == 0);
    }
    assert(radio.available() == 224);
    std::printf("Continuous: 480 bytes clocked after sync, %d reported available\n", radio.available());
}

int main() {
    compare(Path::Firmware, "Firmware", RADIOLIB_SX127X_AUTO_RESTART_RX_MODE_PLL);
    compare(Path::ReadData, "readData only", RADIOLIB_SX127X_AUTO_RESTART_RX_MODE_PLL);
    compare(Path::Fifo, "FIFO burst", RADIOLIB_SX127X_AUTO_RESTART_RX_MODE_PLL);
    compare(Path::Fifo, "FIFO burst without PLL wait", RADIOLIB_SX127X_AUTO_RESTART_RX_MODE_NO_PLL);

    // Negative control: RX mode alone does not guarantee the packet engine is armed.
    startReceiver(RADIOLIB_SX127X_AUTO_RESTART_RX_MODE_OFF);
    chip.inject();
    readSample(Path::Fifo);
    assert(chip.listening() && !chip.armed);
    checkContinuousBuffer();
}
