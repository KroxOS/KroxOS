#!/bin/bash
# Turns the package root into KankaOS. usage: 20-configure.sh ROOT DOWNLOADS
set -euo pipefail
R=${1:?ROOT} D=${2:?DOWNLOADS}; here=$(dirname "$(readlink -f "$0")"); top=$(dirname "$here")
R=$(readlink -f "$R")
[ "$R" != / ] && [ -f "$R/var/lib/dpkg/info/wine.list" ] || { echo "$R is not a KankaOS package root"; exit 1; }
for m in proc sys dev dev/pts; do mountpoint -q "$R/$m" || mount --bind "/$m" "$R/$m"; done
trap 'for m in dev/pts dev sys proc; do umount "$R/$m" || true; done' EXIT
make -C "$top" install DESTDIR="$R" >/dev/null
cp -a --no-preserve=ownership "$here/files/." "$R/"
install -Dm644 -t "$R/usr/share/fonts/truetype/kanka" "$top"/assets/fonts/*
[ ! -e "$R/usr/sbin/policy-rc.d" ] || unlink "$R/usr/sbin/policy-rc.d"
C() { chroot "$R" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin HOME=/root LC_ALL=C.UTF-8 "$@"; }
echo kankaos > "$R/etc/hostname"; printf '127.0.0.1 localhost kankaos\n::1 localhost\n' > "$R/etc/hosts"
sed -i 's/^PRETTY_NAME=.*/PRETTY_NAME="KankaOS 0.1"/; s/^NAME=.*/NAME="KankaOS"/' "$R/usr/lib/os-release"
echo 'en_US.UTF-8 UTF-8' > "$R/etc/locale.gen"; C locale-gen >/dev/null; echo LANG=en_US.UTF-8 > "$R/etc/default/locale"
C ln -sf /usr/share/zoneinfo/Europe/Istanbul /etc/localtime; echo Europe/Istanbul > "$R/etc/timezone"
printf 'XKBMODEL="pc105"\nXKBLAYOUT="tr"\nXKBVARIANT=""\nXKBOPTIONS=""\n' > "$R/etc/default/keyboard"
C id kanka >/dev/null 2>&1 || C useradd -m -s /bin/bash -G sudo,audio,video,render,input,netdev,plugdev kanka
C passwd -d kanka >/dev/null; C passwd -l root >/dev/null
C cp /etc/skel/.bash_profile /etc/skel/.bashrc /home/kanka/
C fc-cache -f
for f in htop python3.12; do a="$R/usr/share/applications/$f.desktop"; [ ! -f "$a" ] || grep -q '^NoDisplay=true' "$a" || echo 'NoDisplay=true' >> "$a"; done
printf '[Default Applications]\ninode/directory=kanka-files.desktop\ntext/html=org.gnome.Epiphany.desktop\nx-scheme-handler/http=org.gnome.Epiphany.desktop\nx-scheme-handler/https=org.gnome.Epiphany.desktop\n' > "$R/etc/xdg/mimeapps.list"
for u in apt-daily.timer apt-daily-upgrade.timer e2scrub_all.timer fstrim.timer dpkg-db-backup.timer NetworkManager-wait-online.service wpa_supplicant.service; do C systemctl disable "$u" >/dev/null 2>&1 || true; done
C systemctl set-default multi-user.target >/dev/null 2>&1; C systemctl enable NetworkManager >/dev/null 2>&1; C systemctl mask NetworkManager-wait-online.service motd-news.timer >/dev/null 2>&1

H="$R/home/kanka"; mkdir -p "$H"/{Downloads,Documents,Pictures,Apps/Notepad++}
unzip -q -o "$D/npp.zip" -d "$H/Apps/Notepad++"
mkdir -p "$R/usr/share/wine/mono"; [ -d "$R/usr/share/wine/mono/wine-mono-8.1.0" ] || tar -xf "$D/mono.tar.xz" -C "$R/usr/share/wine/mono"
mkdir -p "$H/.config"; printf 'XDG_DOWNLOAD_DIR="$HOME/Downloads"\nXDG_DOCUMENTS_DIR="$HOME/Documents"\nXDG_PICTURES_DIR="$HOME/Pictures"\nXDG_DESKTOP_DIR="$HOME"\n' > "$H/.config/user-dirs.dirs"
C chown -R kanka:kanka /home/kanka
# the C: drive is made here, so the first .exe does not wait for it
U() { chroot "$R" /usr/sbin/runuser -u kanka -- /usr/bin/env -i PATH=/usr/bin:/bin HOME=/home/kanka LC_ALL=C.UTF-8 WINEDEBUG=-all "$@"; }
if [ ! -f "$H/.wine/system.reg" ]; then U wineboot -i; U wineserver -w; fi
W="$H/.wine/drive_c/windows"
tar -xf "$D/dxvk.tar.gz" -C "$D"; tar --zstd -xf "$D/vkd3d.tar.zst" -C "$D"
cp "$D"/dxvk-*/x64/*.dll "$D"/vkd3d-proton-*/x64/*.dll "$W/system32/"; cp "$D"/dxvk-*/x32/*.dll "$D"/vkd3d-proton-*/x86/*.dll "$W/syswow64/"
C chown -R kanka:kanka /home/kanka; C chmod 0440 /etc/sudoers.d/kanka
# graphics drivers load from the system itself; in the early image they would add 150 MB to read
C chmod -x /usr/share/initramfs-tools/hooks/kms
# jobs for a system that was just updated; this one never is, and they cost seconds at every start
C systemctl mask ldconfig.service systemd-hwdb-update.service systemd-journal-catalog-update.service systemd-update-done.service >/dev/null 2>&1
sed -i '/pam_lastlog.so/d' "$R/etc/pam.d/login"
C update-initramfs -u -k all
: > "$R/etc/machine-id"
