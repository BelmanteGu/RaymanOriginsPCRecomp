#!/bin/sh
# Online co-op, for people: each player runs the game on their own PC.
#   host (player 1):   sh tools/netplay/play.sh host [players 2-4] [port]
#   others:            sh tools/netplay/play.sh join <host's address> [port]
# The host's saves are used (a client's own are never touched: theirs go to <data>/netplay). The host must be
# reachable on the port (7777, TCP): same LAN, or the port forwarded / a VPN such as Tailscale or ZeroTier.
# NET_DELAY=<frames> (host): input delay, default 3 (LAN); 4-6 over the internet.
# IGPU=1: run on the integrated GPU only (the Vulkan loader is given the Intel driver alone).
set -u
cd "$(dirname "$0")/../.."
[ "${IGPU:-0}" = 1 ] && export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/intel_icd.json VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/intel_icd.json
case "${1:-}" in
  host) exec env USF_NET=host:${3:-7777} USF_NET_PLAYERS=${2:-2} USF_NET_DELAY=${NET_DELAY:-3} private/build/rayman ;;
  join) [ -n "${2:-}" ] || { echo "usage: $0 join <host's address> [port]"; exit 1; }
        exec env USF_NET=join:$2:${3:-7777} private/build/rayman ;;
  *) echo "usage: $0 host [players] [port] | join <address> [port]"; exit 1 ;;
esac
