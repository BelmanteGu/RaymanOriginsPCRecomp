#!/bin/sh
# The online menu end to end on one PC, headless, integrated GPU only: at frame 300 both games open the menu
# (USF_NETMENU); the host makes a room, the client finds it and joins, the host starts; both games start again in the
# session and play. Screenshots of each step in private/lobbytest/{host,client}.
set -u
cd "$(dirname "$0")/../.."
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/intel_icd.json VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/intel_icd.json
D=$PWD/private/lobbytest; rm -rf "$D"; mkdir -p "$D/host/data" "$D/client/data"
SH="310,360,500,700,800"
env USF_HEADLESS=1 USF_DATA="$D/host/data" USF_NET_NAME=Belmante USF_NETMENU=300 \
    USF_INPUT="330-336:A;700-706:A" USF_SHOT=$SH USF_SHOT_DIR="$D/host" timeout 300 private/build/rayman > "$D/host.log" 2>&1 &
env USF_HEADLESS=1 USF_DATA="$D/client/data" USF_NET_NAME=Amigo-PC USF_NETMENU=300 \
    USF_INPUT="330-336:D;360-366:A;500-506:A" USF_SHOT=$SH USF_SHOT_DIR="$D/client" timeout 300 private/build/rayman > "$D/client.log" 2>&1 &
wait
grep -h "^net:" "$D/host.log" | head; echo ---; grep -h "^net:" "$D/client.log" | head
