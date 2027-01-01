#!/bin/bash
# usb-pack.sh OUT KEY.pem : the same version as a pack for sticks (image/usb.sh), with its signed list. After make.sh.
set -euo pipefail; O=$(readlink -f "$1") K=$(readlink -f "$2"); cd "$(dirname "$(readlink -f "$0")")/.."; V=$(cat image/files/usr/share/krox/version); W=$(mktemp -d /tmp/krox-pack.XXXXXX); trap 'rm -rf "${W:?}"' EXIT
bash image/usb.sh "$O/krox-$V.tar.zst" "$W/s" >/dev/null; f=krox-usb-$V.tar.zst; tar -C "$W/s" --sort=name --owner=0 --group=0 -cf - . | zstd -q -19 -o "$O/$f" -f
printf 'version=%s\nfile=%s\nsha256=%s\n' "$V" "$f" "$(sha256sum "$O/$f" | cut -d' ' -f1)" > "$O/usb.index"; openssl pkeyutl -sign -inkey "$K" -rawin -in "$O/usb.index" -out "$O/usb.index.sig"; openssl pkeyutl -verify -pubin -inkey image/files/usr/share/krox/update.pub -rawin -in "$O/usb.index" -sigfile "$O/usb.index.sig"; cp update/usb.sh "$O/"; ls -la "$O"
