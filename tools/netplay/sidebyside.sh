#!/bin/sh
# Online co-op on one PC, to play by hand: host (player 1, left) and a client (player 2, right) in two windows side
# by side, on the integrated GPU only. Click a window: the keyboard / pad play that window's player.
# The host starts from a COPY of your saves (the originals are only read); only the host plays sound.
# usage: sh tools/netplay/sidebyside.sh [fresh]     (fresh: no saves, a new game)
set -u
cd "$(dirname "$0")/../.."
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/intel_icd.json VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/intel_icd.json
unset __NV_PRIME_RENDER_OFFLOAD __GLX_VENDOR_LIBRARY_NAME
export SDL_VIDEO_DRIVER=x11                     # XWayland: the windows can be placed (Wayland places them itself)
D=$PWD/private/sidebyside; rm -rf "$D"; mkdir -p "$D/host/data" "$D/client/data"
SAVES="$HOME/.local/share/rayman-origins-pc/drive_c/Users/player/Documents/My Games/Rayman Origins"
if [ "${1:-}" != fresh ] && [ -d "$SAVES" ]; then
  mkdir -p "$D/host/data/drive_c/Users/player/Documents/My Games"
  cp -r "$SAVES" "$D/host/data/drive_c/Users/player/Documents/My Games/"
fi
RES=944x531
env USF_DATA="$D/host/data" USF_NET=host:7777 USF_NET_PLAYERS=2 RAYMAN_RES=$RES USF_WINPOS=0,80 \
    private/build/rayman > "$D/host.log" 2>&1 &
sleep 1
env USF_DATA="$D/client/data" USF_NET=join:127.0.0.1:7777 RAYMAN_RES=$RES USF_WINPOS=968,80 SDL_AUDIO_DRIVER=dummy \
    private/build/rayman > "$D/client.log" 2>&1 &
wait
