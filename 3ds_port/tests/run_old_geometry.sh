#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
bin=$(mktemp)
trap 'rm -f "$bin"' EXIT
g++ -std=c++17 -O2 -fno-strict-aliasing -fwrapv -ffunction-sections -Wl,--gc-sections \
  -DSH_3DS_PORT -Ibuild/psycross/src/gte -Ibuild/psycross/include \
  -I../pc_port/PsyCross/include -I../pc_port/PsyCross/include/psx tests/old_geometry.cpp -o "$bin"
"$bin"
