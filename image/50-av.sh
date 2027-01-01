#!/bin/bash
# 50-av.sh OUT : the antivirus engine, ClamAV from Ubuntu's own packages, unchanged (GPL-2.0; the source is at
# https://packages.ubuntu.com/source/noble-updates/clamav). Only the parts that look at files and fetch the signatures.
set -euo pipefail; O=$(readlink -m "${1:?OUT}"); W=$(mktemp -d /tmp/krox-50.XXXXXX); trap 'rm -rf "${W:?}"' EXIT; cd "$W"
apt-get download -q clamav clamav-freshclam libclamav12 clamav-base libmspack0t64 attr >/dev/null 2>&1; mkdir x; for f in *.deb; do dpkg-deb -x "$f" x >/dev/null 2>&1; done
mkdir -p "$O/usr/lib/krox/av/certs" "$O/usr/bin" "$O/usr/share/doc/krox-av"; L=x/usr/lib/x86_64-linux-gnu; cp x/usr/bin/{clamscan,freshclam} "$O/usr/lib/krox/av/"
for l in libclamav.so.12 libfreshclam.so.4 libmspack.so.0; do f=$(ls $L/$l.*[0-9] | head -1); cp "$f" "$O/usr/lib/krox/av/$l"; done; strip --strip-unneeded "$O"/usr/lib/krox/av/{clamscan,freshclam,lib*}
cp x/etc/clamav/certs/clamav.crt "$O/usr/lib/krox/av/certs/"; cp x/usr/bin/{getfattr,setfattr} "$O/usr/bin/"; cp x/usr/share/doc/libclamav12/copyright "$O/usr/share/doc/krox-av/copyright"; ls clamav_*.deb > "$O/usr/share/doc/krox-av/version"
