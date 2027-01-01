#!/bin/bash
# usb.sh UPDATE.tar.zst OUT : the few files that turn a FAT32 stick holding the files of the first disc into a stick of this version.
# For machines whose start program cannot read the big part of the disc's stick: everything is on the one partition it was started from.
set -euo pipefail; P=$(readlink -f "${1:?UPDATE}") O=$(readlink -m "${2:?OUT}"); cd "$(dirname "$(readlink -f "$0")")"; W=$(mktemp -d); trap 'rm -rf "${W:?}"' EXIT
mkdir -p "$O/live" "$O/krox" "$O/boot/grub" "$W/p" "$W/i/scripts"; tar -P -I zstd -xf "$P" -C "$W/p"; cp "$W/p/kernel" "$W/p/extra.img" "$O/krox/"
cp files/etc/initramfs-tools/scripts/krox "$W/i/scripts/"; (cd "$W/i"; find . | sort | cpio -o -H newc -R 0:0 --quiet) > "$O/live/initrd-krox.img"
L="$W/p/root"; mkdir -p "$L/home/krox"; cp files/etc/skel/.bash* "$L/home/krox/"; : > "$L/home/krox/.hushlogin"; chown -R 0:0 "$L"; chown -R 1000:1000 "$L/home/krox"; chmod 750 "$L/home/krox"
rm -f "$O/live/krox.squashfs"; mksquashfs "$L" "$O/live/krox.squashfs" -noappend -quiet -no-progress -comp zstd; cp grub-usb.cfg "$O/boot/grub/grub.cfg"
cp files/usr/bin/krox-usb "$O/krox-usb"
