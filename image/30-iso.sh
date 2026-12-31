#!/bin/bash
# usage: KROX=system.img 30-iso.sh ROOT DOWNLOADS OUT.iso   (reads ROOT, changes nothing in it)
# One file that starts from a stick or a disc, with BIOS, UEFI and Secure Boot (Ubuntu's signed start files).
set -euo pipefail
R=${1:?ROOT} D=${2:?DOWNLOADS} O=${3:?OUT}; here=$(dirname "$(readlink -f "$0")"); W=$(mktemp -d "$(dirname "$O")/iso.XXXXXX"); I="$W/cd"
mkdir -p "$I/live" "$I/boot/grub/fonts" "$I/boot/grub/i386-pc" "$I/EFI/BOOT"
cp "$(ls "$R"/boot/vmlinuz-* | tail -1)" "$I/live/vmlinuz"; cp "$(ls "$R"/boot/initrd.img-* | tail -1)" "$I/live/initrd.img"; chmod 644 "$I"/live/*
fw=(); for f in mellanox qcom qed netronome dpaa2 cxgb4 cxgb3 bnx2x liquidio ueagle-atm; do fw+=("usr/lib/firmware/$f"); done   # servers and phones
# The big part is packed once and kept; it is packed again only after 10-packages or 20-configure ran.
base="$(dirname "$O")/base.squashfs"
if [ ! -f "$base" ] || [ "$R/boot" -nt "$base" ] || [ "$R/var/lib/dpkg/status" -nt "$base" ]; then
    echo "Packing the big part (only this time)"
    mksquashfs "$R" "$base.new" -noappend -quiet -no-progress -comp zstd -Xcompression-level "${LEVEL:-9}" -b 128K -wildcards \
        -e 'boot/vmlinuz*' 'boot/initrd*' 'proc/*' 'sys/*' 'dev/*' 'run/*' 'tmp/*' 'var/lib/apt/lists/*' 'var/cache/apt/*' 'var/log/*' root/.cache etc/resolv.conf var/lib/dbus/machine-id "${fw[@]}"
    mv "$base.new" "$base"
fi
ln "$base" "$I/live/filesystem.squashfs"
# our own programs and settings lie on top of it, a few hundred KB
L="$W/layer"; top=$(dirname "$here"); mkdir -p "$L"; make -C "$top" install DESTDIR="$L" >/dev/null
cp -a --no-preserve=ownership "$here/files/." "$L/"; mkdir -p "$L/home/krox"; cp "$L"/etc/skel/.bash* "$L/home/krox/"
chown -R 0:0 "$L"; chown -R 1000:1000 "$L/home/krox"; chmod 750 "$L/home/krox"; chmod 440 "$L/etc/sudoers.d/krox"
git -C "$top" describe --always --dirty > "$L/etc/krox-build" 2>/dev/null || true
mksquashfs "$L" "$I/live/krox.squashfs" -noappend -quiet -no-progress -comp zstd
sed "s/noresume/noresume ${EXTRA_OPTS:-}/; s|/krox/kernel$|/krox/kernel ${KROX_OPTS:-}|" "$here/grub.cfg" > "$I/boot/grub/grub.cfg"; cp "$here/boot.png" "$I/boot/grub/"
cp -r "$here/theme" "$I/boot/grub/theme"; for s in 18 26; do grub-mkfont -s $s -o "$I/boot/grub/fonts/krox$s.pf2" "$here/../assets/fonts/BarlowSemiCondensed-SemiBold.ttf"; done
cp /usr/share/grub/unicode.pf2 "$I/boot/grub/fonts/"
cp /usr/lib/grub/i386-pc/*.{mod,lst} "$I/boot/grub/i386-pc/"
grub-mkimage -O i386-pc-eltorito -p /boot/grub -o "$I/boot/grub/i386-pc/eltorito.img" biosdisk iso9660 part_gpt part_msdos search
# our own kernel and its system
if [ -n "${KROX:-}" ]; then mkdir -p "$I/krox"; make -C "$top" kernel >/dev/null; cp "$top/build/krox-kernel" "$I/krox/kernel"; cp "$KROX" "$I/krox/system.img"; fi
mkdir -p "$I/boot/grub/x86_64-efi"; cp /usr/lib/grub/x86_64-efi/*.{mod,lst} "$I/boot/grub/x86_64-efi/"
S="$D/sb/usr/lib"
cp "$(ls "$S"/shim/shimx64.efi.signed.latest "$S"/shim/shimx64.efi.signed 2>/dev/null | head -1)" "$I/EFI/BOOT/BOOTX64.EFI"
cp "$S/grub/x86_64-efi-signed/gcdx64.efi.signed" "$I/EFI/BOOT/grubx64.efi"; cp "$S/shim/mmx64.efi" "$I/EFI/BOOT/"
truncate -s 12M "$W/efi.img"; mkfs.vfat -n KROXEFI "$W/efi.img" >/dev/null; mcopy -s -i "$W/efi.img" "$I/EFI" ::
# started from a stick, GRUB looks on this small partition first; send it to the big one
mkdir -p "$W/hop/boot/grub"; printf 'search --no-floppy --set=root --file /live/filesystem.squashfs\nset prefix=($root)/boot/grub\nconfigfile $prefix/grub.cfg\n' > "$W/hop/boot/grub/grub.cfg"
mcopy -s -i "$W/efi.img" "$W/hop/boot" ::
xorriso -as mkisofs -quiet -r -J -joliet-long -V KROXOS -iso-level 3 -o "$O" \
    --grub2-mbr /usr/lib/grub/i386-pc/boot_hybrid.img -partition_offset 16 --mbr-force-bootable \
    -append_partition 2 28732ac11ff8d211ba4b00a0c93ec93b "$W/efi.img" -appended_part_as_gpt -iso_mbr_part_type a2a0d0ebe5b9334487c068b6b72699c7 \
    -c /boot/boot.cat -b /boot/grub/i386-pc/eltorito.img -no-emul-boot -boot-load-size 4 -boot-info-table --grub2-boot-info \
    -eltorito-alt-boot -e '--interval:appended_partition_2:::' -no-emul-boot "$I"
echo "Left over: $W"
