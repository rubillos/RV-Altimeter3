#!/usr/bin/env bash
set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
deps="$root/.pio/libdeps/release"
lib="$deps/RadioLib/src"
if [[ ! -f "$lib/RadioLib.h" || ! -f "$deps/elapsedMillis/elapsedMillis.h" ]]; then
    echo "Run pio run -e release first to install the project's libraries." >&2
    exit 1
fi

# Keep the firmware unchanged. Substitute just the board headers and SPI hardware.
work=$(mktemp -d "${TMPDIR:-/tmp}/tpms-test.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
cp "$root/src/packets.cpp" "$work/packets.cpp"
cp "$root/src/packets.h" "$work/packets.h"
cp "$root"/src/{defs.h,tires.h,tires.cpp,tireDisplay.cpp,prefs.h,prefs.cpp} "$work/"
touch "$work"/{WProgram,beep,Arduino,Adafruit_GFX,Adafruit_RA8875,Preferences,touchscreen,png,gps}.h
mkdir "$work"/{fonts,graphics}
touch "$work"/fonts/FreeSansBold{9pt7b,14pt7b,24pt7bCustom,30pt7b}.h "$work/graphics/Tire2.png.h"
cd "$work"

flags=(-std=c++17 -Wall -O1 -g -I. -I"$lib" -I"$deps/elapsedMillis")
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi
"${CXX:-c++}" "${flags[@]}" -c "$lib"/{Hal,Module,modules/SX127x/SX1278,modules/SX127x/SX127x,protocols/PhysicalLayer/PhysicalLayer,utils/Utils}.cpp
for mode in normal debug compare tires; do
    testflags=("${flags[@]}")
    source_file=receiver.cpp
    if [[ "$mode" == debug ]]; then testflags+=(-DPACKET_DEBUG); fi
    if [[ "$mode" == compare ]]; then source_file=compare.cpp; fi
    if [[ "$mode" == tires ]]; then source_file=wheel_test.cpp; fi
    "${CXX:-c++}" "${testflags[@]}" "$root/test/receiver/$source_file" ./*.o -o receiver
    ./receiver
    echo "TPMS receiver tests passed ($mode)"
done
