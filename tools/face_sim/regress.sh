#!/usr/bin/env bash
# Pixel regression check for the face engine.
#
#   tools/face_sim/regress.sh save    # build, render every case as the baseline
#   tools/face_sim/regress.sh check   # build, render again, diff against baseline
#
# Frames go to tools/face_sim/out/{baseline,current} (git-ignored). The sim
# is deterministic (fixed seed and 33 ms ticks), so a pure refactor must
# report "same" for every case. Diff sheets for changed cases land in
# tools/face_sim/out/current/<case>_diff.png.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=$ROOT/tools/face_sim/out
SIM=$ROOT/build/face_sim/face_sim
PY=${PYTHON:-$ROOT/.venv/bin/python3}
[ -x "$PY" ] || PY=python3  # needs Pillow
mode=${1:-check}

cmake -S "$ROOT/tools/face_sim" -B "$ROOT/build/face_sim" >/dev/null
if ! log=$(cmake --build "$ROOT/build/face_sim" --target face_sim 2>&1) || grep -qE "error|warning" <<< "$log"; then
  grep -E "error|warning" <<< "$log" || echo "$log"
  echo "build failed"
  exit 1
fi

# name | scenario | depth | transition | edges
CASES="
tour_auto   tour    60 0 1
tour_morph  tour    60 1 1
tour_slide  tour    60 2 1
tour_turn   tour    60 3 1
tour_wipe   tour    60 4 1
tour_flat   tour     0 0 1
tour_deep   tour   100 0 2
edges_off   tour    60 3 0
gaze        gaze    60 0 1
fx          fx      60 0 1
sleep       sleep   60 0 1
gallery     gallery 60 0 1
mouths      mouths  60 0 1
trio        trio    60 0 1
"

dir=$OUT/current
[ "$mode" = save ] && dir=$OUT/baseline
mkdir -p "$dir"
[ -f "$OUT/.gitignore" ] || printf '*\n' > "$OUT/.gitignore"

fail=0
while read -r name scenario depth style edges; do
  [ -z "$name" ] && continue
  "$SIM" "$scenario" "$dir/$name.bin" "$depth" "$style" "$edges" >/dev/null
  if [ "$mode" = check ]; then
    if [ ! -f "$OUT/baseline/$name.bin" ]; then
      printf '%-12s no baseline (check out a known-good commit and run "save")\n' "$name"
      fail=1
      continue
    fi
    printf '%-12s ' "$name"
    "$PY" "$ROOT/tools/face_sim/diff.py" "$OUT/baseline/$name.bin" "$dir/$name.bin" \
      --sheet "$dir/${name}_diff.png" --quiet || fail=1
  fi
done <<< "$CASES"

if [ "$mode" = save ]; then
  echo "baseline saved to $dir"
elif [ $fail -ne 0 ]; then
  echo "some cases differ or have no baseline (see $dir/*_diff.png)"
  exit 1
else
  echo "all cases match the baseline"
fi
