#!/usr/bin/env bash
# Linked flash/RAM size of the face engine, plus line counts.
#
#   tools/face_sim/size.sh          # read the current build/pipo_idf.map
#   tools/face_sim/size.sh build    # run idf.py build first
#
# Needs ESP-IDF on PATH (source export.sh). Restores sdkconfig after a
# build, since idf.py rewrites it.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
if [ "${1:-}" = build ]; then
  idf.py build 2>&1 | grep -E " warning: | error: |binary size" || true
  git checkout -- sdkconfig 2>/dev/null || true
fi

printf '%-28s %8s %8s %8s %8s\n' object total code rodata ram
python -m esp_idf_size --format csv --files build/pipo_idf.map 2>/dev/null |
  awk -F'","' '/mochi_eyes_engine|face_raster|face_shapes/ && !seen[$1]++ {
    gsub(/"/, "", $1); printf "%-28s %8d %8d %8d %8d\n", $1, $2, $7, $12, $3
    t += $2; c += $7; r += $12; m += $3 }
    END { printf "%-28s %8d %8d %8d %8d\n", "TOTAL", t, c, r, m }'

echo
wc -l components/pipo_core/src/mochi_eyes_engine.cpp \
      components/pipo_core/include/pipo/mochi_eyes_engine.hpp \
      components/pipo_core/src/face_raster.cpp \
      components/pipo_core/src/face_shapes.cpp \
      components/pipo_core/include/pipo/face_shapes.hpp \
      components/pipo_core/include/pipo/face_raster.hpp \
      components/pipo_core/include/pipo/face_pose.hpp \
      components/pipo_core/include/pipo/spring.hpp
