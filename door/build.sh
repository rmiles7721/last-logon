#!/bin/sh
# Build Last Logon for Linux (test) and 32-bit Windows (BBS-PC).
# OD = patched OpenDoors checkout with build-lin and build-w32 already built.
OD=${OD:-/tmp/gh/OpenDoors}
set -e
mkdir -p bin
gcc -O2 -Wall -Wno-format-truncation -I"$OD/include" -o bin/lastlogon src/*.c "$OD/build-lin/lib/libODoors.a" -lpthread -lm -lutil 2>&1
i686-w64-mingw32-gcc -O2 -Wall -Wno-format-truncation -mwindows -DOD_WIN32_STATIC -I"$OD/include" -o bin/lastlogon.exe src/*.c "$OD/build-w32/lib/libODoors-static.a" -lws2_32 -lwinmm -lgdi32 -lcomctl32 -lwinhttp -luser32 -ladvapi32 -static-libgcc 2>&1
ls -la bin
