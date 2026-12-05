#!/bin/sh
# Builds the A380X flight logger (macOS, arm64 + x86_64) after its offline test.
# Usage: tools/flight_log/build.sh <X-Plane SDK dir> <output dir>
set -e
SDK=$1; OUT=$2; HERE=$(cd "$(dirname "$0")" && pwd)
FLAGS="-Wall -Wextra -Werror -DAPL=1 -DIBM=0 -DLIN=0 -DXPLM200=1 -DXPLM210=1 -I$SDK/CHeaders/XPLM"
mkdir -p "$OUT"
clang $FLAGS "$HERE/test_flight_log.c" -o "$OUT/test_flight_log"
"$OUT/test_flight_log" "$OUT/test-run"
clang $FLAGS -arch arm64 -arch x86_64 -bundle -F"$SDK/Libraries/Mac" -framework XPLM "$HERE/flight_log.c" -o "$OUT/mac.xpl"
codesign -s - -f "$OUT/mac.xpl"
echo "built $OUT/mac.xpl"
