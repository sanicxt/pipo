#!/usr/bin/env bash
# Builds and runs the gesture classifier host test (gesture_test.cpp).
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=$ROOT/build/gesture_sim
mkdir -p "$OUT"
c++ -std=c++17 -O2 -Wall -Wextra -Werror \
  -I "$ROOT/components/pipo_core/include" \
  "$ROOT/tools/gesture_sim/gesture_test.cpp" \
  "$ROOT/components/pipo_core/src/gesture_classifier.cpp" \
  -o "$OUT/gesture_test"
"$OUT/gesture_test"
