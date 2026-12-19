# RV-Altimeter 3

A GPS based altimeter and speedometer, with an RF receiver for RV tire pressure monitoring.

# Prior Development

Development was done a few years ago.

Last known working build used this platform:
; platform = https://github.com/pioarduino/platform-espressif32/releases/download/stable/platform-espressif32.zip

Significant work was done to optimize drawing to the screen, using double buffering and the unique 8-bit color mode of the display conrtoller. The menu system also makes use of the screen's text modes for fast drawing.

platformio.ini was updated recently to the current later platform, which builds, though the build has not been tested on the hardware as it is in our RV in storage and not currently accessible.

The last change in the code was to address a problem experienced with the hardware where tpms packets would stop being received after some random amount of time. Code was added to reset the radio in these cases. This partially fixed the problem, but seems like a band aid rather than a proper fix.

# Tasks

1. [x] Create a README.md file which documents the project.
2. [x] Move all of the libdeps to the latest compatible versions.
   Both PlatformIO environments build with the pinned dependencies. Keep GFX on 1.x for the offset display canvas and RadioLib on 7.x for the current SX1278 API. The updated firmware still needs testing in the RV.
3. [x] Inspect the TPMS packet reception code, looking for problems.
   Fixed the one-minute health check that put the SX1278 in standby. Added recovery for missed interrupts and FIFO overruns, and stopped radio resets from extending tire reading lifetimes. Both firmware builds and the host receiver tests pass. The original intermittent stalls predate the health check and still need verification in the RV.
4. [x] Check the checksum validation in packet reception.
   Preserved bit 7 for sums from 0x80 through 0xFF and retained the overflow rule used by rtl_433. Both builds and the host tests pass. The 0xA9 sync pattern supplies the first checksum bit. Consider that constraint when investigating direct reception.
5. [x] Investigate whether directly controlling the RF receiver would provide more reliable reception.
   A direct FIFO read with hardware auto-restart preserved a repeat in the host simulation and reduced SPI transfers from 29 to 6. Keep the existing firmware until an [RV comparison](docs/TPMS-reception.md) shows whether this improves reception or prevents stalls.
6. [x] Inspect GPS code looking for issues.
   Fixed startup without a receiver, stale fixes and motion history, GPS simulation, speed units, negative elevations and daylight saving transitions. Both firmware builds and the GPS and TPMS host tests pass. Check live 4 Hz updates, reacquisition and the dashboard in the RV.
7. [x] Fix tire alarms, signed temperatures, stale readings and saved measurements.
   Separated wheel status from pressure and temperature. Zero pressure and fast leaks trigger red alarms. Low batteries have a visible warning. Saved readings carry their sensor ID and return in gray. The receiver tests include 0 and 190 psi, negative temperatures, stale data and timeout rollover.
8. [x] Fix settings indicators and keep simulated tire readings separate from live data.
   Slash indicators now follow the active setting. Fake Sensors starts off at each boot. Simulated readings are marked SIM, cannot replace live data and never enter saved measurements or pairing suggestions.
9. [x] Fix sensor pairing cancellation, duplicate IDs and memory leaks.
   Pairing changes take effect only after confirmation. Reject invalid and duplicate IDs and clear the prior sensor's readings on replacement. The menu tests exercise 100 repeated visits.
10. [x] Reduce menu stack usage and monitor the loop task's remaining stack.
   Reused menu controls and keypad storage. The compiled main menu stack frame dropped to 304 bytes in release and 288 in debug. Check the minimum free loop stack in the serial log after exercising nested menus in the RV.
11. [x] Prevent display freezes during calibration or a stuck RA8875 wait.
   Preserve the last good calibration until Done, drain uncalibrated touches and retry display initialization after faults. The custom RA8875 driver now limits busy waits to 100 ms. See the [driver setup](README.md#before-building-a-fresh-checkout) for a fresh checkout. Test recovery with the real panel.
12. [x] Correct time-zone boundary calculations and update regional coverage.
   Fixed crossings at polygon vertices, added Atlantic Canada coverage and updated western Canadian clock rules. The offline map still approximates some borders and local exceptions.
13. [x] Apply the same GPS speed validation in MPH and KPH.
   Validate the receiver's raw speed against a common 130 km/h ceiling before converting units. GPS tests cover both unit settings and the cutoff.
14. [x] Reduce ADC and light-sensor work and keep monitoring responsive during menu interactions.
   Share voltage samples for 250 ms, skip unused light readings and service GPS and TPMS during button feedback and calibration. Both firmware builds and the receiver, GPS, menu and touch host tests pass. Hardware verification remains open.

15. [x] Track both custom driver forks as Git submodules.
   Keep the display optimizations and timeout fix in the RA8875 fork. Use the [recursive checkout instructions](README.md#before-building-a-fresh-checkout) and publish driver revisions before updating the main project.

Keep this file updated as tasks are completed.
