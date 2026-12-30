#!/bin/bash
# Installs the packages into an existing debootstrap root. usage: 10-packages.sh ROOT
set -euo pipefail
R=$1; here=$(dirname "$(readlink -f "$0")")
M=${MIRROR:-http://archive.ubuntu.com/ubuntu}
cat > "$R/etc/apt/sources.list" <<L
deb $M noble main restricted universe multiverse
deb $M noble-updates main restricted universe multiverse
deb http://security.ubuntu.com/ubuntu noble-security main restricted universe multiverse
L
printf '#!/bin/sh\nexit 101\n' > "$R/usr/sbin/policy-rc.d"; chmod +x "$R/usr/sbin/policy-rc.d"
printf 'path-exclude=/usr/share/doc/*\npath-include=/usr/share/doc/*/copyright\npath-exclude=/usr/share/man/*\npath-exclude=/usr/share/info/*\n' > "$R/etc/dpkg/dpkg.cfg.d/kanka"
for m in proc sys dev dev/pts; do mountpoint -q "$R/$m" || mount --bind "/$m" "$R/$m"; done
trap 'for m in dev/pts dev sys proc; do umount "$R/$m" || true; done' EXIT
chroot "$R" dpkg --add-architecture i386
export DEBIAN_FRONTEND=noninteractive LC_ALL=C
chroot "$R" apt-get update -q
chroot "$R" apt-get dist-upgrade -y -q
chroot "$R" apt-get install -y -q --no-install-recommends $(cat "$here/packages.txt")
chroot "$R" apt-get clean
