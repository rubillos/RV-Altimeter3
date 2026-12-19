#!/usr/bin/env bash
set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/touch-test.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
# Exercise the firmware with a fake RA8875 and a scripted interrupt source.
cp "$root"/src/{touchscreen.cpp,touchscreen.h,pins.h,defs.h} "$work/"
touch "$work"/{Adafruit_GFX,Adafruit_RA8875,RA8875_Buffer8,SimplyAtomic,beep,button,elapsedMillis,mainMenu}.h
flags=(-std=c++17 -Wall -O1 -g -I"$work")
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi
"${CXX:-c++}" "${flags[@]}" "$root/test/touch/touch.cpp" -o "$work/touch"
"$work/touch"
echo "Touchscreen tests passed"

# Test the driver itself as well, with just the SPI device and WAIT pin simulated.
touch "$work"/{WProgram,Adafruit_SPIDevice}.h
"${CXX:-c++}" "${flags[@]}" -I"$root/lib/Adafruit_RA8875" "$root/test/touch/driver_test.cpp" -o "$work/driver_test"
"$work/driver_test"
echo "RA8875 driver tests passed"
