#!/usr/bin/env bash
# Builds ZMK for the modulo dev board as one UF2 for its bootloader: ZMK for
# the app core and the BLE controller (Zephyr's hci_ipc) for the net core.
# Both come from the same ZMK workspace every time, so the controller always
# matches the Bluetooth host in ZMK. Run inside the ZMK dev container.
#
#   build-uf2.sh -s <shield> [-s <shield>...] [-c <config dir>] [-m <module dir>...]
#                [-b <board>] [-o <output dir>] [-- <extra CMake args for ZMK>]
#
#   -s  shield to build (repeat for split halves, e.g. -s kb_left -s kb_right)
#   -c  ZMK config directory (the one with <shield>.keymap / .conf / west.yml)
#   -m  extra Zephyr module, e.g. the keyboard's own repository (repeatable).
#       This module is always added.
#   -b  app core board target (default: modulo_dev_board/nrf5340/cpuapp/zmk)
#   -o  output directory (default: ./build)
#
# Output: <output dir>/<shield>.uf2 for each shield, to copy to the
# MODULOBOOT drive. hci_ipc is built once and merged into each of them.

set -euo pipefail

MODULE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ZMK_WORKSPACE="${ZMK_WORKSPACE:-/workspaces/zmk}"
BOARD=modulo_dev_board/nrf5340/cpuapp/zmk
OUT="$PWD/build"
CONFIG=
SHIELDS=()
MODULES=("$MODULE")

usage() {
	sed -n '2,20p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
	exit "${1:-0}"
}

while getopts "s:c:m:b:o:h" opt; do
	case "$opt" in
	s) SHIELDS+=("$OPTARG") ;;
	c) CONFIG="$(cd "$OPTARG" && pwd)" ;;
	m) MODULES+=("$(cd "$OPTARG" && pwd)") ;;
	b) BOARD="$OPTARG" ;;
	o) OUT="$OPTARG" ;;
	h) usage 0 ;;
	*) usage 1 ;;
	esac
done
shift $((OPTIND - 1))
[ "${1:-}" = "--" ] && shift
[ "${#SHIELDS[@]}" -gt 0 ] || usage 1

mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"

# The net core target of the same board (and revision, if any).
NET_BOARD="${BOARD%%/*}/nrf5340/cpunet"
EXTRA_MODULES="$(IFS=';'; echo "${MODULES[*]}")"
MERGEHEX="$ZMK_WORKSPACE/zephyr/scripts/build/mergehex.py"
UF2CONV="$ZMK_WORKSPACE/zephyr/scripts/build/uf2conv.py"

echo "==> hci_ipc ($NET_BOARD)"
(cd "$ZMK_WORKSPACE" && west build -p auto -d "$OUT/hci_ipc" -b "$NET_BOARD" \
	zephyr/samples/bluetooth/hci_ipc -- -DZEPHYR_EXTRA_MODULES="$MODULE")

for shield in "${SHIELDS[@]}"; do
	echo "==> ZMK $shield ($BOARD)"
	cmake_args=(-DSHIELD="$shield" -DZMK_EXTRA_MODULES="$EXTRA_MODULES")
	[ -n "$CONFIG" ] && cmake_args+=(-DZMK_CONFIG="$CONFIG")
	(cd "$ZMK_WORKSPACE/app" && west build -p auto -d "$OUT/$shield" -b "$BOARD" -- \
		"${cmake_args[@]}" "$@")

	# mergehex.py fails if the two images overlap; uf2conv.py numbers the
	# blocks through the whole file, as the bootloader requires. The family
	# ID is the board's (Kconfig.defconfig), as in ZMK's own zmk.uf2.
	family_id="$(sed -n 's/^CONFIG_BUILD_OUTPUT_UF2_FAMILY_ID="\(.*\)"$/\1/p' \
		"$OUT/$shield/zephyr/.config")"
	[ -n "$family_id" ] || { echo "no UF2 family ID in the ZMK build" >&2; exit 1; }
	python3 "$MERGEHEX" -o "$OUT/$shield/app-net.hex" \
		"$OUT/$shield/zephyr/zmk.hex" "$OUT/hci_ipc/zephyr/zephyr.hex"
	python3 "$UF2CONV" -c -f "$family_id" -o "$OUT/$shield.uf2" "$OUT/$shield/app-net.hex"
	echo "==> $OUT/$shield.uf2"
done
