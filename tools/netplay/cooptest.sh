#!/bin/sh
# Online co-op test on one PC: a host (player 1) and a client (player 2) of the same session (USF_NET over
# localhost), headless and unpaced, on the integrated GPU only. The host goes through the menus and plays; the
# client joins the level (A on its pad) and plays another pattern. Both take screenshots at the same frames and hash
# their state (statediff.py); the screenshots of the two should show the same game.
# usage: sh tools/netplay/cooptest.sh <frames> [port]
set -u
cd "$(dirname "$0")/../.."
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/intel_icd.json VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/intel_icd.json
unset __NV_PRIME_RENDER_OFFLOAD __GLX_VENDOR_LIBRARY_NAME
N=${1:-8000}; PORT=${2:-7777}
D=private/cooptest; rm -rf $D; mkdir -p $D/host/data $D/client/data
H=""; f=600
while [ $f -lt 5000 ]; do H="$H$f-$((f+8)):A;"; f=$((f+120)); done
while [ $f -lt $N ]; do H="$H$f-$((f+300)):R;$((f+20))-$((f+40)):A;$((f+170))-$((f+180)):X;"; f=$((f+360)); done
C=""; f=4300
while [ $f -lt 5200 ]; do C="$C$f-$((f+8)):A;"; f=$((f+90)); done
while [ $f -lt $N ]; do C="$C$f-$((f+200)):R;$((f+60))-$((f+90)):A;$((f+120))-$((f+150)):A;$((f+250))-$((f+300)):L;"; f=$((f+330)); done
SHOTS="$(seq 4000 500 $N | tr '\n' ',')"
common="USF_HEADLESS=1 RAYMAN_FPS=0 USF_STOPFRAME=$N USF_SHOT=$SHOTS ${BOTH_ENV:-}"   # BOTH_ENV / CLIENT_ENV: more for both / the client
env $common USF_DATA=$PWD/$D/host/data USF_NET=host:$PORT USF_NET_PLAYERS=2 USF_INPUT="$H" \
    USF_STATEHASH=$PWD/$D/host.hash USF_SHOT_DIR=$PWD/$D/host timeout $((N / 8 + 180)) private/build/rayman > $D/host.log 2>&1 &
sleep 1
env $common ${CLIENT_ENV:-} USF_DATA=$PWD/$D/client/data USF_NET=join:127.0.0.1:$PORT USF_INPUT="$C" \
    USF_STATEHASH=$PWD/$D/client.hash USF_SHOT_DIR=$PWD/$D/client timeout $((N / 8 + 180)) private/build/rayman > $D/client.log 2>&1 &
wait
grep -h "^net:\|Vulkan device:" $D/host.log | head -20; echo ---; grep -h "^net:\|Vulkan device:" $D/client.log | head -20
for a in $D/host/*.ppm; do b=$D/client/$(basename $a); [ -f "$b" ] && { cmp -s $a $b && echo "$(basename $a) same" || echo "$(basename $a) differs"; }; done
