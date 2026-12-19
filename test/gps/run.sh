#!/usr/bin/env bash
set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
deps=.pio/libdeps/release
libs=(elapsedMillis Time Timezone/src RTClib/src sunset/src)
flags=(-std=c++17 -Wall -O1 -g -DARDUINO=100 -Itest/gps/stubs -Isrc -Ilib/RingBuff -Ilib/ZoneCalc)
for lib in "${libs[@]}"; do
    if [[ ! -d "$deps/$lib" ]]; then
        echo "Run pio run -e release first to install the project's libraries." >&2
        exit 1
    fi
    flags+=(-I"$deps/$lib")
done
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/gps-test.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
"${CXX:-c++}" "${flags[@]}" test/gps/gps_test.cpp src/gps.cpp lib/ZoneCalc/ZoneCalc.cpp \
    "$deps"/{Time/Time,Timezone/src/Timezone,RTClib/src/RTClib,sunset/src/sunset}.cpp \
    -o "$work/gps_test"
"$work/gps_test"
echo "GPS tests passed"
