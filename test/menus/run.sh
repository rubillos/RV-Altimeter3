#!/usr/bin/env bash
set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
deps="$root/.pio/libdeps/release/elapsedMillis"
if [[ ! -f "$deps/elapsedMillis.h" ]]; then
    echo "Run pio run -e release first to install the project's libraries." >&2
    exit 1
fi

# Copy the UI unchanged so its quoted includes resolve to the host stand-ins.
work=$(mktemp -d "${TMPDIR:-/tmp}/menus-test.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
cp "$root"/src/{button,menu,pairMenu}.{h,cpp} "$work/"
touch "$work"/{Arduino,Adafruit_RA8875,beep,dataDisplay,defs,gps,mainMenu,packets,prefs,textManager,tires,touchscreen}.h
flags=(-std=c++17 -Wall -O1 -g -DARDUINO=100 -I"$work" -I"$deps")
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi
"${CXX:-c++}" "${flags[@]}" "$root/test/menus/menus.cpp" -o "$work/menus"
"$work/menus"
echo "Menu tests passed"
