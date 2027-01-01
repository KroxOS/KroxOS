#!/bin/bash
# Stacks the wanted state under /run/nextroot and starts the system anew from it; the kernel keeps running (systemd soft-reboot).
# If anything here does not work, the same happens at a normal restart: the wish stays on the disk until it was done.
export PATH=/usr/sbin:/usr/bin:/sbin:/bin; . /usr/share/krox/layers.sh; N=/run/nextroot
[ -f "$X/time/want" ] || exit 1
systemctl stop getty@tty1.service; loginctl terminate-user 1000 2>/dev/null
# two stacks must never write to one layer: the files of people are let go here before they are put together again
for i in $(seq 40); do umount /home 2>/dev/null; mountpoint -q /home || break; sleep 0.1; done
if ! mountpoint -q /home; then
    low=/run/krox/top:/run/krox/base; mkdir -p $N; sync
    # systemd lets go of everything under /run on the way: krox-hold.service puts these three back
    for m in disk base top; do echo "/run/krox/$m $(findmnt -no SOURCE,FSTYPE,OPTIONS "/run/krox/$m")"; done > /run/krox/parts
    krox_time && krox_update && krox_compose $N && [ -x $N/usr/lib/systemd/systemd ] && systemctl soft-reboot && exit 0
    umount -R $N 2>/dev/null
fi
systemctl reboot
