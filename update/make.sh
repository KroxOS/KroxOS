#!/bin/bash
# update/make.sh OUT KEY.pem : makes the update package of this source and its signed list.
# The version is in image/files/usr/share/krox/version, what is new in update/notes.txt (lines "tr=..." and "en=...").
set -euo pipefail; O=$(readlink -m "${1:?OUT}") K=$(readlink -f "${2:?KEY}"); cd "$(dirname "$(readlink -f "$0")")/.."
V=$(cat image/files/usr/share/krox/version); W=$(mktemp -d); trap 'rm -rf "${W:?}"' EXIT; mkdir -p "$O" "$W/p/root" "$W/x"
grep -q "kernel $V," kernel/main.c || { echo "kernel/main.c does not say $V" >&2; exit 1; }
make all kernel >/dev/null
# the desktop on Linux
make install DESTDIR="$W/p/root" >/dev/null; cp -a --no-preserve=ownership image/files/. "$W/p/root/"; install -Dm644 image/files/etc/initramfs-tools/scripts/krox "$W/p/root/usr/share/krox/layers.sh"; rm -rf "${W:?}/p/root/etc/initramfs-tools" "${W:?}/p/root/etc/skel"; chmod 440 "$W/p/root/etc/sudoers.d/krox"
# the start-up script goes behind the early system as a small archive of its own
mkdir -p "$W/i/scripts"; cp image/files/etc/initramfs-tools/scripts/krox "$W/i/scripts/krox"; (cd "$W/i"; find . | sort | cpio -o -H newc -R 0:0 --quiet) > "$W/p/initrd-krox.img"
# the antivirus engine, as Ubuntu built it (image/50-av.sh); for our own kernel it comes through the home folder
A=${AV:-$(dirname "$ROOT")/av}; [ -x "$A/usr/lib/krox/av/clamscan" ] || image/50-av.sh "$A"; cp -a "$A/." "$W/p/root/"
cp image/grub-disk.cfg "$W/p/grub.cfg"; cp image/grub-usb.cfg "$W/p/grub-usb.cfg"
# our own kernel, and the desktop programs for it
cp build/krox-kernel "$W/p/kernel"; mkdir -p "$W/x/usr/bin" "$W/x/usr/share/krox"; for b in tone bar box comp do hw store snapcopy guard gate bench edit show app splash files power run settings shot tasks term wm; do install -m755 "build/krox-$b" "$W/x/usr/bin/"; done
ln -sf krox-do "$W/x/usr/bin/krox-say"; for c in krox-snap krox-cmd hud ghost freeze thaw limit snapshot crash-test radar kroxhelp bench krox-av krox-key krox-idle; do cp -a "image/files/usr/bin/$c" "$W/x/usr/bin/"; done; mkdir -p "$W/x/usr/share/icons/hicolor/scalable/apps" "$W/x/usr/share/applications"; cp image/files/usr/share/icons/hicolor/scalable/apps/krox-{edit,show}.svg "$W/x/usr/share/icons/hicolor/scalable/apps/"; cp image/files/usr/share/applications/krox-{edit,show}.desktop "$W/x/usr/share/applications/"; cp image/files/usr/share/krox/bashrc "$W/x/usr/share/krox/"; cp -a "$W/p/root/usr/share/krox/apps" "$W/p/root/usr/share/krox/sdk" "$W/x/usr/share/krox/"; cp -a --no-preserve=ownership image/kernel-files/. "$W/x/"; cp image/files/usr/bin/krox-update "$W/x/usr/bin/"; cp image/files/usr/share/krox/{version,update.pub} "$W/x/usr/share/krox/"
# Wi-Fi for our own kernel: the driver as a program, and the card's firmware as Realtek gives it out
B="$PWD/build/wifi" bash wifi/build.sh >/dev/null 2>&1; strip -o "$W/x/usr/bin/krox-wifi" build/wifi.out; mkdir -p "$W/x/usr/lib/firmware/rtw89"; cp "${ROOT:?}/usr/lib/firmware/rtw89/rtw8851b_fw.bin.zst" "$W/x/usr/lib/firmware/rtw89/"; if [ -f wifi/good.bin ]; then mkdir -p "$W/x/usr/share/krox"; cp wifi/good.bin "$W/x/usr/share/krox/wifi-good.bin"; fi
# things the first Krox image does not have; ROOT is the package root the images are made of
R=${ROOT:?ROOT: the package root}; L=usr/lib/x86_64-linux-gnu; mkdir -p "$W/x/$L"; for b in nice renice mktemp cmp flock sync truncate base64 cksum sha1sum sha512sum uniq tac xargs split shuf realpath od printf install nl paste join comm fold fmt factor printenv link unlink mkfifo mountpoint watch vmstat pmap w users lscpu whereis getopt zstd openssl egrep fgrep gunzip zcat; do cp -L "$R/usr/bin/$b" "$W/x/usr/bin/"; done; cp -L "$R/$L/libxcb-present.so.0" "$W/x/$L/"
# sound: the words of ALSA, and the part of Wine that speaks them
mkdir -p "$W/x/usr/share/alsa/cards" "$W/x/$L/wine/x86_64-windows" "$W/x/home/krox/.wine/drive_c/windows/system32"; cp -r "$R/usr/share/alsa/alsa.conf" "$R/usr/share/alsa/pcm" "$R/usr/share/alsa/ctl" "$W/x/usr/share/alsa/"; cp "$R/usr/share/alsa/cards/aliases.conf" "$W/x/usr/share/alsa/cards/"; for d in "$W/x/$L/wine/x86_64-windows" "$W/x/home/krox/.wine/drive_c/windows/system32"; do cp "$R/$L/wine/x86_64-windows/winealsa.drv" "$d/"; done
[ "$(id -u)" = 0 ] && chown -R 0:0 "$W/x" "$W/p"; python3 kernel/mkimg.py "$W/x" "$W/p/extra.img" >/dev/null
f=krox-$V.tar.zst; tar -C "$W/p" --sort=name --owner=0 --group=0 --mtime=@$(git log -1 --format=%ct) -cf - . | zstd -q -19 -o "$O/$f" -f
{ echo "version=$V"; echo "base=$(cat update/base)"; echo "file=$f"; echo "size=$(stat -c %s "$O/$f")"; echo "sha256=$(sha256sum "$O/$f" | cut -d' ' -f1)"; cat update/notes.txt; } > "$O/index"
openssl pkeyutl -sign -inkey "$K" -rawin -in "$O/index" -out "$O/index.sig"
openssl pkeyutl -verify -pubin -inkey image/files/usr/share/krox/update.pub -rawin -in "$O/index" -sigfile "$O/index.sig" >/dev/null || { echo "The key does not fit update.pub" >&2; exit 1; }
cat "$O/index"
