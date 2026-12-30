#!/bin/bash
# usage: 30-iso.sh ROOT OUT.iso   (reads ROOT, changes nothing in it)
set -euo pipefail
R=${1:?ROOT} O=${2:?OUT}; here=$(dirname "$(readlink -f "$0")"); I=$(mktemp -d "$(dirname "$O")/iso.XXXXXX")
mkdir -p "$I/live" "$I/boot/grub/fonts"
cp "$(ls "$R"/boot/vmlinuz-* | tail -1)" "$I/live/vmlinuz"; cp "$(ls "$R"/boot/initrd.img-* | tail -1)" "$I/live/initrd.img"
fw=(); for f in mellanox qcom qed netronome dpaa2 cxgb4 cxgb3 bnx2x liquidio ueagle-atm; do fw+=("usr/lib/firmware/$f"); done   # servers and phones
mksquashfs "$R" "$I/live/filesystem.squashfs" -noappend -quiet -no-progress -comp zstd -Xcompression-level "${LEVEL:-19}" -b 512K -wildcards \
    -e 'boot/vmlinuz*' 'boot/initrd*' 'proc/*' 'sys/*' 'dev/*' 'run/*' 'tmp/*' 'var/lib/apt/lists/*' 'var/cache/apt/*' 'var/log/*' root/.cache etc/resolv.conf var/lib/dbus/machine-id "${fw[@]}"
cp "$here/grub.cfg" "$I/boot/grub/grub.cfg"; cp "$here/boot.png" "$I/boot/grub/"
grub-mkfont -s 22 -o "$I/boot/grub/fonts/kanka.pf2" "$here/../assets/fonts/BarlowSemiCondensed-SemiBold.ttf"
grub-mkrescue -o "$O" "$I" -- -volid KANKAOS 2>&1 | tail -1
echo "Left over: $I"
