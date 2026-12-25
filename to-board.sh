#!/bin/bash
# Copyright 2026 rhacker.
# SPDX-License-Identifier: GPL-2.0-only
#
# Sends the newest build to the Orange Pi 5 Plus. Then "sudo nova" there starts it.
#   ./to-board.sh            build/kernel8.img next to this script
#   ./to-board.sh <folder>   the build of another copy, e.g. ../MoMiKernel-opi5p
#   ./to-board.sh undo       back to the kernel that was there before
set -euo pipefail
BOARD=${BOARD:-rhacker@192.168.1.247}
DIR=${BOARD_DIR:-/boot/momi}
stop() { echo "to-board: $*" >&2; exit 1; }
board() { ssh -o BatchMode=yes -o ConnectTimeout=5 "$BOARD" "$@"; }

if [ "${1:-}" = undo ]; then
    board "cd '$DIR' && [ -f kernel8.img.old ] && mv kernel8.img kernel8.img.tmp && mv kernel8.img.old kernel8.img && mv kernel8.img.tmp kernel8.img.old && sync" \
        || stop "could not go back (board off or asleep, or no older kernel there)"
    echo "The kernel from before is back. Start it on the board with: sudo nova"; exit
fi

SRC=$(realpath "${1:-$(dirname "$0")}"); IMG=$SRC/build/kernel8.img
[ -s "$IMG" ] || stop "$IMG does not exist, build it first"

# U-Boot (booti) needs the arm64 image header: "ARMd" at byte 56, text_offset 0 at byte 8
[ "$(od -An -tx1 -j56 -N4 "$IMG" | tr -d ' \n')" = 41524d64 ] \
    || stop "$IMG has no arm64 image header, so U-Boot can not start it. Is it the Raspberry Pi 4 build?"
[ "$(od -An -tx8 -j8 -N8 "$IMG" | tr -d ' \n')" = 0000000000000000 ] \
    || stop "text_offset in the image header is not 0, U-Boot would jump to the wrong place"

NEWER=$(find "$SRC/kernel" -type f -newer "$IMG" -print -quit)
[ -z "$NEWER" ] || echo "Note: ${NEWER#"$SRC"/} is newer than the build. Did you forget to build?"

SUM=$(sha256sum < "$IMG" | cut -d' ' -f1)
# first a new file, checked, then swapped: a broken transfer never replaces a good kernel
board "set -e; cd '$DIR'; cat > kernel8.img.new
    [ \"\$(sha256sum < kernel8.img.new | cut -d' ' -f1)\" = $SUM ] || { rm -f kernel8.img.new; echo 'the file arrived damaged' >&2; exit 1; }
    if [ -f kernel8.img ] && cmp -s kernel8.img kernel8.img.new; then rm kernel8.img.new; echo 'This build is already on the board.'; exit; fi
    [ ! -f kernel8.img ] || cp kernel8.img kernel8.img.old
    mv kernel8.img.new kernel8.img; sync" < "$IMG" || stop "not sent. Is the board on and awake?"
echo "On the board: $(stat -c %s "$IMG") bytes, built $(date -r "$IMG" '+%d.%m. %H:%M:%S'). Start it there with: sudo nova"
