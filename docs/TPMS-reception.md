# TPMS reception on the Heltec WiFi LoRa 32 V2

**Keep RadioLib 7.8.1 and the SX1278 packet engine for now.** The first hardware experiment worth running is a direct 16-byte FIFO read through RadioLib's existing SPI module. It eliminates two opportunities to discard a repeat packet. The original intermittent freezes remain unexplained.

## Where a repeat can be lost

The [receiver](../src/packets.cpp) checks for `PayloadReady` after DIO0 interrupts and every 100 ms as a fallback. It samples RSSI without changing mode. Then two things happen on every successful read.

1. [RadioLib's `readData()`](https://github.com/jgromes/RadioLib/blob/7.8.1/src/modules/SX127x/SX127x.cpp) drains the FIFO and clears all IRQ flags. Writing a one to `FifoOverrun` in `RegIrqFlags2` also empties the FIFO, even when clearing flags is the only intent.
2. The firmware calls `startReceive()`. RadioLib enters standby, sets up DIO0, clears the FIFO again and returns to RX.

The [SX1278 datasheet](https://cdn.sparkfun.com/assets/7/7/3/2/2/SX1276_Datasheet.pdf) (pp. 60, 99, 104) describes automatic restart after the FIFO drains. With the documented reset values and our setup, the simulator reads back `RegSyncConfig` (`0x27`) as `0xB0`. Bits 7–6 are `10`, so restart is already enabled with a PLL lock wait. Verify that value on the board.

## Host comparison

Run `bash test/receiver/run.sh` after installing the release dependencies. The [comparison](../test/receiver/compare.cpp) uses the actual driver, simulated registers and the same TST-507 frame. Counts include IRQ and RSSI reads and exclude initialization. All three paths use the default restart setting.

| Read path | SPI transfers | SPI bytes | Mode writes | FIFO clears | Second frame after forced pause |
|---|---:|---:|---:|---:|---|
| Current firmware | 29 | 73 | 2 | 2 | Cleared |
| `readData()` alone | 14 | 43 | 0 | 1 | Cleared |
| Direct FIFO burst | 6 | 27 | 0 | 0 | Still readable |

The test inserts a 20 ms gap on the virtual clock just after the last FIFO byte, then injects a complete repeat before cleanup resumes. This shows how a repeat could be lost. It leaves open how often that gap occurs and why reception sometimes stops for minutes. The model omits RF acquisition and PLL timing. With automatic restart disabled, the model stays in RX but cannot accept another frame.

In January 2024, commit `f0eedd4` removed the per-packet restart and `f4f5382` restored it after stalls. That experiment used RadioLib 6.x, retained `readData()` and called `getRSSI(true)` after the read. It did not test a FIFO burst with the current RSSI handling.

## Continuous bit capture

`receiveDirect()` bypasses the packet engine and changes the receiver trigger from RSSI to none. On the [Heltec board](WiFi_LoRa_32_V2(433,470-510).PDF), DIO1 (GPIO35) supplies the clock and DIO2 (GPIO34) supplies data. At 19.2 kb/s, a [200 ms menu delay](../src/pairMenu.cpp) spans 480 bytes if the clock runs continuously. Feeding that many bits after sync into [RadioLib's buffer](https://github.com/jgromes/RadioLib/blob/7.8.1/src/protocols/PhysicalLayer/PhysicalLayer.cpp) without reads made `available()` wrap to zero at 256 bytes and report 224 at the end.

Reserve continuous capture for diagnosing sync. Buffer the bitstream independently of the UI, starting before sync, then test both Manchester alignments. Reusing `0xA9` still assumes the first checksum bit is one. A direct FIFO read preserves that limitation too. Both packet paths still need prompt service when the UI is busy, since the chip waits for the FIFO to drain before restarting.

## Test in the RV

1. Turn off fake sensors. Alternate current firmware, experimental firmware, then current firmware on the same board and antenna. Use a second receiver to record which sensor bursts actually aired. Include normal dashboard use and menu activity.
2. For the experiment, keep radio setup, validation, polling, watchdog and overrun recovery. After checking the flags and RSSI, use `radioModule.SPIreadRegisterBurst(RADIOLIB_SX127X_REG_FIFO, 16, raw)` and skip the per-packet restart. The burst call returns no status, so keep the chip health checks. Fall back to the current path if restart settings fail readback. Test `01` (no PLL wait) separately.
3. Count raw frames, Manchester and checksum failures, polling recoveries, overruns and resets. Compare valid bursts per sensor, repeats and longest gaps against the reference. Save the 115200-baud `TPMS reset` line before each reinitialization. Check mode, DIO0, IRQ flags and raw age. A short raw age during a five-minute timeout points to rejected frames.
4. Adopt the change only if it consistently reduces missed bursts or stalls without introducing false readings or slowing the display. A gain confined to duplicate packets leaves the freeze question open.
