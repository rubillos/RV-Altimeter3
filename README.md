# RV-Altimeter 3

<img align="right" src="graphics/PX3-Flat.png" width="180" alt="Penguin Express splash screen">

RV-Altimeter 3 is the ESP32 dashboard for the Penguin Express. It combines GPS speed and altitude with a six-wheel tire pressure monitoring system (TPMS) using TST-507 sensors. The 800 × 480 touchscreen also shows tire temperatures, heading, local time and the next sunrise and sunset.

Both **release** and **debug** builds compile with pioarduino `55.03.35`. The one-minute radio health check previously left the receiver in standby. The fix has passed simulation. The earlier intermittent loss of tire sensor packets still needs investigation on the RV.

## Using the dashboard

On first startup, tap the three calibration targets until they turn green. Tap the test screen to check where the yellow dots appear, then press **Done**. To repeat this later, choose **Main Menu → Calibrate Screen**.

| Tap here | What happens |
| --- | --- |
| Speed or altitude in the top row | Show speed and altitude history graphs. Tap again to restore the clock, heading, sunrise and sunset. |
| Middle of the screen, including either graph | Open **Main Menu**. |
| A tire marked **Not Paired** | Open pairing for that wheel. |
| Elsewhere in the tire area | Show temperatures in °F for four seconds, then return to pressure in psi. |
| Anywhere on a dimmed screen | Wake the display. Tap again to operate it. |

**Acquiring** means the dashboard is waiting for its first GPS fix. Tire monitoring continues even if the GPS is disconnected. If the fix drops later, the last speed, heading and altitude turn gray and the graphs pause. A 2D fix updates speed and heading. Altitude needs a 3D fix and shows `--` until one arrives. The clock can keep running on valid GPS time at the last known location.

Choose **System Info → MPH** or **KPH** to change speed units. Switching units clears the speed graph so its samples all use the same scale. Both modes accept GPS speeds up to 130 km/h (about 80.8 mph). Altitude stays in feet above mean sea level, including negative elevations.

### Pairing and reading the tires

1. Open **Main Menu → Pair Sensors** and choose the wheel position. The rear row runs from left outer to left inner, right inner and right outer.
2. Enter the six-digit hexadecimal sensor ID, including any leading zeros, or tap a matching ID under **Recent Sensors**. This list shows live packets received while the pairing screen is open.
3. Tap **Pair Sensor** to confirm or **Back** to cancel. An ID must be nonzero and unique. Replacing a sensor clears that wheel's measurements. Check **Sensor Log** for a new packet with the expected ID and wheel position.

**Gray readings** are saved or stale. They can appear immediately after startup, before the first packet arrives. `--` means the wheel is waiting for data and `??` means the sensor has timed out. The 20-minute timer starts at boot or pairing and restarts on a real reading. When parked, expired readings turn gray and change to `??` once timeout checks resume. Unavailable or simulated GPS motion cannot defer a timeout.

On the first boot after this update, the dashboard ignores older cached measurements because they lack a sensor ID and source. Existing settings and valid pairings remain. If two wheels shared an ID, the first keeps it and the other needs pairing. New saved readings include the sensor ID and preserve negative temperatures.

**Set Tire Alarms** applies one set of limits to all six wheels. The firmware defaults are 80 psi minimum, 120 psi maximum and 140 °F maximum. The tire outline turns orange within 5 psi or 5 °F of a limit and red when the reading reaches or crosses it, including zero pressure. **LEAK** is a red fast-leak alarm. **LOW BAT** warns of a low sensor battery. **LEAK+BAT** means both flags are set. These warnings are visual. The buzzer provides touch feedback and signals some radio resets.

## Hardware

The target is a **Heltec WiFi LoRa 32 V2** with an onboard SX1278 and 128 × 64 OLED. The radio listens for 433.92 MHz on-off keying (OOK) from the tire sensors. The external display uses a separate SPI bus. The u-blox GNSS receiver shares the OLED's I²C bus.

| Connection | ESP32 GPIO assignments |
| --- | --- |
| RA8875 display on HSPI | SCK 17, MOSI 23, MISO 36, CS 22, reset 32 |
| RA8875 touch and busy signals | INT 37, WAIT 39 |
| OLED (`0x3C`) and u-blox GNSS (`0x42`) | SDA 4, SCL 15, OLED reset 16 |
| Onboard SX1278 | SCK 5, MOSI 27, MISO 19, CS 18, reset 14, DIO0 26, DIO1 35 |
| Power and switch | VExt enable 21 (active low), scaled voltage and switch input 2, switch ground 13 |
| Other peripherals | Buzzer 25 (active low), light sensor 38 |

See [pin definitions](src/pins.h) and the [board and display documentation](docs/). GPIO 2 expects a scaled signal from the RV's 12 V supply. With **System Info → Dim Screen** enabled, a reading above 13 V resets the 20-minute dimming timer. A dashboard tap sets the remaining time to 10 minutes. The light sensor currently has no effect on brightness.

## Building and uploading

Use PlatformIO with the Arduino framework and Git. [platformio.ini](platformio.ini) selects the `heltec_wifi_lora_32_v2` board, platform and external dependencies. The build uses the [font](src/fonts/) and [graphics](src/graphics/) headers directly.

### Before building a fresh checkout

Clone the project with its two driver submodules. Git checks out the exact revisions recorded by the main project.

```sh
git clone --recurse-submodules https://github.com/rubillos/RV-Altimeter3.git
cd RV-Altimeter3
```

For an existing checkout, save any local driver changes first. After pulling an update, run these commands from the project root.

```sh
git submodule update --init --recursive
git submodule status
```

The [RA8875 fork](https://github.com/rubillos/Adafruit_RA8875) includes the layer switching, 8-bit pixel transfers, WAIT pin support and busy timeouts. The [Heltec fork](https://github.com/rubillos/Heltec_ESP32) includes the custom OLED settings. Both URLs are in [.gitmodules](.gitmodules). No separate driver patch is needed.

When changing a driver, commit and push it to its fork first. Then stage its directory in the main repository and commit the new revision there. This keeps each published dashboard revision reproducible.

### PlatformIO commands

Run the release build from the directory containing `platformio.ini`.

```sh
pio run -e release
```

The image is written to `.pio/build/release/firmware.bin`. For a debug build, use `pio run -e debug`.

With the board connected over USB, upload the release build and open the serial monitor at 115200 baud.

```sh
pio run -e release -t upload
pio device monitor -e release
```

### Testing GPS without the board

After building the release firmware, run `bash test/gps/run.sh` with a C++17 compiler. The [GPS tests](test/gps/gps_test.cpp) simulate u-blox reports and use the project's actual clock, time zone, solar calculations and history buffers. They cover startup without a receiver, stale and invalid data, reacquisition, unit changes, simulated fixes, timer rollover and daylight saving transitions. Set `SANITIZE=1` to run with AddressSanitizer and UndefinedBehaviorSanitizer.

### Testing TPMS reception without the board

After the release build installs the dependencies, run `bash test/receiver/run.sh` with a C++17 compiler on the host. The [test](test/receiver/receiver.cpp) runs the firmware's packet monitor and RadioLib against simulated SX1278 registers, FIFO and interrupts. It checks the sample capture, malformed Manchester pairs, missed interrupts, recovery from standby and a 2½-hour simulated run. It runs with and without `PACKET_DEBUG`. Set `SANITIZE=1` to enable AddressSanitizer and UndefinedBehaviorSanitizer.

The same script [tests the wheel display and saved readings](test/receiver/wheel_test.cpp) and compares the current receive path, a direct FIFO read and continuous bit capture. [TPMS reception on the Heltec](docs/TPMS-reception.md) explains the simulated packet loss and how to test the alternatives in the RV. The firmware still uses RadioLib's packet receiver.

### Testing menus and calibration without the board

Run `bash test/menus/run.sh` for settings indicators, pairing, duplicate IDs, cancellation and repeated visits. Run `bash test/touch/run.sh` for calibration and fault recovery with a simulated touchscreen. It also tests the actual RA8875 driver with a stuck WAIT pin or busy register. Both scripts accept `SANITIZE=1`. In the RV, verify that the labels fit on the actual display and check the serial log for minimum free loop stack after visiting the pairing screen from the main menu.

### TST-507 checksum

Byte 0 holds the checksum. Add bytes 1 through 7, including the flags and high pressure bits. Keep the low byte of the total and set bit 7 if the total exceeds `0xFF`. A total of `0x80` stays `0x80`, and a total of `0x239` becomes `0xB9`. This follows the [rtl_433 decoder](https://github.com/merbanan/rtl_433/pull/2664/files) used for [TST-507 sensors](https://github.com/merbanan/rtl_433/issues/2819). The simple modulo-256 rule in the bundled reference fails on several [published EezTire captures](https://github.com/merbanan/rtl_433/issues/2657).

The SX1278 sync word `0xA9` consumes the first Manchester pair, `01`. Restoring it sets checksum bit 7 to one, leaving seven independently received checksum bits. A checksum below `0x80` cannot sync at this alignment. The host test checks all 1,786 possible totals directly and exercises the carry boundary through the simulated radio.

## Diagnostics

- If the **display stays blank**, look for `RA8875 Not Found!` or `RA8875 offline` on the serial monitor. A busy wait that reaches 100 ms stops display I/O. The main loop continues monitoring GPS and radio between display initialization attempts, spaced at least 15 seconds apart. Interrupted first-time calibration restarts after recovery. Recalibration preserves the previous settings until **Done**.
- For **GPS problems**, check **System Info → GPS Status** and the serial monitor at 115200 baud. A reported loss of fix takes effect immediately. After 1.5 seconds without a new navigation report, the dashboard marks the readings stale. After five seconds of silence it retries the GPS connection. Reports without a fix still count as a working connection. Missing or invalid time and unavailable solar events show `--`.
- For **missing tire readings**, check signal strength and packet age in **Sensor Log**. The log holds 100 entries, newest first, including IDs with no assigned wheel. A count in parentheses indicates repeats. `B` means low battery and `F` means fast leak.
- After five minutes without an accepted RF packet, the firmware restarts the receiver and logs **Packet Radio Reset**. The `last` value is the time since the last successful raw read, including frames that failed validation. The counter under **System Info → GPS Status** includes startup and subsequent initialization attempts. Resetting the radio leaves each tire's 20-minute timeout unchanged.
- If reception stops in the RV, save the serial output at 115200 baud. A `TPMS reset` line records the reason, elapsed times, operating mode, interrupt flags, DIO0 level and interrupt count before reset. A short raw age at a five-minute timeout means the receiver has been reading frames that failed validation. `TPMS recovered payload by polling` means the firmware found data without seeing a new interrupt.
- For **bench testing**, **System Info → Fake Sensors** injects packets tagged **SIM**. A matching wheel can show a magenta **SIM** reading until a real packet arrives or the wheel expires. Simulated packets never refresh the radio watchdog, extend wheel timeouts, enter pairing suggestions or replace saved data. Turning the setting off immediately removes the overlay. Fake Sensors starts off after every reboot.
- **Fake GPS** supplies simulated values after two seconds without a real fix, even without a receiver. Look for **SIM** in place of the satellite count. A real fix takes priority and clears the simulated history. The Fake GPS setting persists across reboots.

## How the firmware works

- The [main loop](src/main.cpp) services the radio, GPS and tire monitors. The [GPS module](src/gps.cpp) requests automatic 4 Hz NAV-PVT reports and processes each receiver timestamp once. If the module rejects automatic reporting, the firmware polls for one complete report every 250 ms with a 100 ms response timeout. Each graph holds 400 samples.
- [ZoneCalc](lib/ZoneCalc/) uses bundled North American maps and regional clock rules, including [Canada's 2026 changes](https://nrc.canada.ca/en/certifications-evaluations-standards/canadas-official-time/time-zones-daylight-saving-time). The firmware refreshes the zone and solar events on reacquisition, at minute boundaries and after a change of 0.005° in latitude or longitude. The offline boundaries are approximate and omit some local exceptions.
- The [packet receiver](src/packets.cpp) checks RadioLib's payload-ready flag after DIO0 interrupts and every 100 ms as a fallback. It reads 16 bytes, rearms the receiver, restores the leading bits consumed by sync detection, validates Manchester I pairs and checks the eight-byte packet's checksum. The [tire handler](src/tires.cpp) matches accepted IDs to wheels. The [TST-507 reference](reference/tst_tpms/README.md) includes example captures.
- [Dashboard drawing](src/dataDisplay.cpp) uses the RA8875's two 8-bit RGB332 layers for double buffering. The ESP32 reuses a 330 × 72 pixel canvas for individual fields. It checks the radio between drawing steps and switches the visible layer after drawing the tires.
- [Menus](src/menu.cpp) use the RA8875's hardware text mode with [custom spacing and kerning](src/textManager.cpp). [Preferences](src/prefs.cpp) store calibration, sensor assignments, limits and switches in the ESP32's `altometer` namespace. A `PREFS_VERSION` mismatch clears that namespace.
