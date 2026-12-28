#!/usr/bin/env bash
# Renders the standard set of face GIFs + contact sheets into
# tools/face_sim/out (git-ignored).
#
#   tools/face_sim/render_all.sh
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=$ROOT/tools/face_sim/out
SIM=$ROOT/build/face_sim/face_sim
PY=${PYTHON:-$ROOT/.venv/bin/python3}
[ -x "$PY" ] || PY=python3  # needs Pillow

cmake -S "$ROOT/tools/face_sim" -B "$ROOT/build/face_sim" >/dev/null
cmake --build "$ROOT/build/face_sim" --target face_sim >/dev/null
mkdir -p "$OUT"
[ -f "$OUT/.gitignore" ] || printf '*\n' > "$OUT/.gitignore"

# name | scenario | depth | transition | edges | extra render.py args
while read -r name scenario depth style edges extra; do
  [ -z "$name" ] && continue
  "$SIM" "$scenario" "$OUT/$name.bin" "$depth" "$style" "$edges" >/dev/null
  # shellcheck disable=SC2086
  "$PY" "$ROOT/tools/face_sim/render.py" "$OUT/$name.bin" "$OUT/$name" $extra >/dev/null
  rm -f "$OUT/$name.bin" "$OUT/$name.bin.labels"
  echo "$OUT/$name.gif"
done <<'EOF'
gallery          gallery 60 0 1 --labeled --cols 5
acts             acts    60 0 1 --labeled --cols 6
tour_auto        tour    60 0 1
tour_morph       tour    60 1 1
tour_slide       tour    60 2 1
tour_turn        tour    60 3 1
tour_wipe        tour    60 4 1
tour_turn_edges0 tour    60 3 0
tour_turn_edges1 tour    60 3 1
tour_turn_edges2 tour    60 3 2
tour_flat_depth0 tour     0 0 1
tour_depth100    tour   100 0 1
gaze             gaze    60 0 1
effects          fx      60 0 1
sleep            sleep   60 0 1
mouths           mouths  60 0 1
effects_trio     trio    60 0 1 --labeled --cols 8
EOF

# The pre-3D engine from main, for comparison (needs -DFACE_SIM_OLD_REV=main).
if cmake --build "$ROOT/build/face_sim" --target face_sim_old >/dev/null 2>&1; then
  "$ROOT/build/face_sim/face_sim_old" tour "$OUT/old_engine_tour.bin" >/dev/null
  "$PY" "$ROOT/tools/face_sim/render.py" "$OUT/old_engine_tour.bin" "$OUT/old_engine_tour" >/dev/null
  rm -f "$OUT/old_engine_tour.bin" "$OUT/old_engine_tour.bin.labels"
  echo "$OUT/old_engine_tour.gif"
fi
