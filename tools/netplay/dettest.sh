#!/bin/sh
# Determinism test for online co-op: the game twice, headless and unpaced, with the same scripted input and the
# virtual clock (USF_VCLOCK), each writing a hash of its state every frame (USF_STATEHASH). Then statediff.py shows
# the first frame where the two runs differ and which pages of .data.
# usage: sh tools/netplay/dettest.sh <frames> [extra env assignments...]
set -u
cd "$(dirname "$0")/../.."
N=${1:-3000}; shift 2>/dev/null || true
D=private/dettest; mkdir -p $D
IN=""
f=600
while [ $f -lt 3000 ]; do IN="$IN$f-$((f+8)):A;"; f=$((f+120)); done
while [ $f -lt $N ]; do
  IN="$IN$f-$((f+300)):R;$((f+20))-$((f+40)):A;$((f+90))-$((f+130)):A;$((f+170))-$((f+180)):X;$((f+220))-$((f+260)):A;"
  f=$((f+360))
done
for r in a b; do
  rm -rf $D/$r; mkdir -p $D/$r/data                 # own, empty data folder: never the player's saves, same start
  env USF_DATA=$PWD/$D/$r/data USF_HEADLESS=1 RAYMAN_FPS=0 USF_VCLOCK=1 USF_INPUT="$IN" USF_STATEHASH=$PWD/$D/$r.hash USF_SHOT="$N" \
      USF_SHOT_DIR=$PWD/$D/$r "$@" timeout $((N / 30 + 120)) private/build/rayman > $D/$r.log 2>&1 &
done
wait
.venv/bin/python -I tools/netplay/statediff.py $D/a.hash $D/b.hash
