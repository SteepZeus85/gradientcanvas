#!/usr/bin/env bash
# Builds the plugin (Linux) and runs every test host against it.
#   tests/run_tests.sh              build + all tests
#   tests/run_tests.sh path/to.so   test an existing build (e.g. an older version, to compare)
#
# Needs: Qt 6 dev (qmake6), g++, python3, and the OpenRGB source in ./OpenRGB
# (checked out at the commit matching your OpenRGB).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
O="$ROOT/OpenRGB"
B="$ROOT/build"
T="$B/tests"
mkdir -p "$B" "$T"

if [ $# -ge 1 ]; then
    PLUGIN="$(realpath "$1")"
else
    (cd "$B" && qmake6 "$ROOT/GradientCanvasPlugin.pro" 'QMAKE_CXXFLAGS+=-Wall -Wextra' >/dev/null && make -j"$(nproc)" >/dev/null)
    PLUGIN="$B/libGradientCanvasPlugin.so"
fi

# Stubs for the many interface methods the tests don't care about, generated from
# OpenRGB's own headers so they always match the plugin API
python3 "$ROOT/tests/genstubs.py" "$O/RGBController/RGBControllerInterface.h" RGBControllerInterface "$T/ctl_stubs.inc" \
  GetName,GetLocation,GetSerial,GetZoneCount,GetZoneName,GetZoneStartIndex,GetZoneLEDsCount,GetZoneType,GetZoneMatrixMapWidth,GetZoneMatrixMapHeight,GetZoneMatrixMapData,SetColor,GetColor,GetLEDCount,UpdateLEDs,SetCustomMode,GetColorsPointer,RegisterUpdateCallback,UnregisterUpdateCallback,SignalUpdate >/dev/null
python3 "$ROOT/tests/genstubs.py" "$O/OpenRGBPluginInterface.h" OpenRGBPluginAPIInterface "$T/api_stubs.inc" \
  LogEntry,GetRGBControllers,GetSettings,SetSettings,SaveSettings,GetConfigurationDirectory,GetProfileList >/dev/null

FLAGS="-std=c++17 -fPIC -O1 -I$T -I$O -I$O/RGBController -I$O/dependencies/json $(pkg-config --cflags --libs Qt6Widgets) -lpthread"
for p in smoke multi netsim; do g++ "$ROOT/tests/$p.cpp" -o "$T/$p" $FLAGS; done

export QT_QPA_PLATFORM=offscreen
cd "$T"   # tests write plugins/settings/ here

echo "== Single window"
rm -rf plugins; ./smoke "$PLUGIN" 2>/dev/null | grep -E "FAIL|PASSED|FAILED|plugin:"

echo "== OpenRGB service simulation (RAM 80 ms per write)"
for m in "1:normal echoes" "2:merged echoes" "3:most echoes missing"; do
    rm -rf plugins; printf "%-22s" "${m#*:}"; ./netsim "$PLUGIN" 80 "${m%%:*}" 6 2>/dev/null
done

echo "== Two windows (writes per 500 ms; the window in control writes ~15)"
rm -rf plugins
./multi "$PLUGIN" A 14000 > a.log 2>/dev/null & sleep 2.5
./multi "$PLUGIN" B 10000 > b.log 2>/dev/null & BP=$!
sleep 2.5; kill -STOP $BP; sleep 6; kill -CONT $BP; wait
echo "  freeze  A (tray copy):  $(cat a.log)"
echo "          B (new window): $(cat b.log)"
echo "  Expected: B keeps control through its 6 s freeze, A only takes over after B exits."
