#!/bin/bash
# data.sh OUT [MB] : an empty krox-data.img, the file on a stick in which both kernels keep what people do (see krox-usb keep).
set -eu; export LC_ALL=C; cd "$(dirname "$(readlink -f "$0")")"; O=$(readlink -m "${1:?OUT}"); M=$(mktemp -d); trap 'mountpoint -q "$M" && umount "$M"; rmdir "$M"' EXIT
rm -f "$O"; truncate -s "${2:-4000}M" "$O"; mkfs.ext4 -q -F -m 0 -E lazy_itable_init=0,nodiscard -L KROXDISK "$O"; mount -o loop,noatime "$O" "$M"
mkdir -p "$M/krox" "$M/updates" "$M/data/up" "$M/data/work"; echo 0.4 > "$M/krox/installed"; : > "$M/krox/usb"; "${STORE:-../build/krox-store}" make "$M"; umount "$M"; e2fsck -fp "$O" >/dev/null || [ $? -lt 2 ]
