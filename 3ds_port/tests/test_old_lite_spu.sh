#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/lite"; rmdir "$tmp"' EXIT
cross=../pc_port/PsyCross
audio=$cross/src/audio
reverb=$audio
flag=
if [ "${1:-}" = --room ]; then
    python3 tools/prepare_audio.py
    reverb=build/audio
    flag=-DSH_EXPECT_ROOM=1
fi
g++ -std=c++17 -O2 -Wall -fwrapv -DSH_STAGE11A_TRACEFIX=1 $flag -Istage11a_b -Iinclude -I"$reverb" -I"$audio" -I"$cross/include" -I"$cross/include/psx" \
    stage11a_b/PsyX_SPUCore.cpp "$reverb/PsyX_SPUReverb.cpp" tests/old_lite_spu.cpp tests/stage9_core_stubs.cpp -o "$tmp/lite"
"$tmp/lite"
