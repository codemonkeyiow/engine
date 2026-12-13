#!/usr/bin/env bash
# Rebuild the fleet GLBs with the local Sculta WASM CLI.
set -euo pipefail
SCULTA=(node /home/user/Work/tools/sculta-3d/bin/sculta.mjs)
SRC="$(cd "$(dirname "$0")" && pwd)"
OUT="$(cd "$SRC/.." && pwd)"
PREV="$OUT/previews"
mkdir -p "$PREV"
for name in curiosity opportunity sojourner mro odyssey; do
  echo "===== $name ====="
  "${SCULTA[@]}" eval --strict --critique --scene \
    --out "$OUT/$name.glb" \
    --render "$PREV/$name.png" \
    --size 720 \
    "$SRC/$name.sculta"
done
