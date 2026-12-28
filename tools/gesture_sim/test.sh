#!/usr/bin/env bash
# Builds and runs the gesture classifier's host test: gesture_mc, a Monte
# Carlo run of simulated people, surfaces (desk, mat, bed) and sensors
# through the real classifier. Exits non-zero below its targets.
# Extra arguments go to gesture_mc, e.g. `test.sh -n 10 -o pat -v`.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=$ROOT/build/gesture_sim
mkdir -p "$OUT"
c++ -std=c++17 -O2 -Wall -Wextra -Werror -I "$ROOT/components/pipo_core/include" \
    "$ROOT/tools/gesture_sim/gesture_mc.cpp" "$ROOT/components/pipo_core/src/gesture_classifier.cpp" \
    -o "$OUT/gesture_mc"
"$OUT/gesture_mc" "$@"
