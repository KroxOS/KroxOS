#!/bin/bash
# The time machine on real overlay mounts over a small ext4 image. Needs root and loop devices; touches nothing outside its own folder.
set -u; cd "$(dirname "$0")/.."; W=$(mktemp -d /tmp/krox-snap.XXXXXX) || exit 1; bad=0
ok() { if [ "$2" = "$3" ]; then echo "PASS $1"; else echo "FAIL $1: [$2] not [$3]"; bad=1; fi; }
truncate -s 1500M "$W/img"; mkfs.ext4 -q "$W/img"; mkdir "$W/k" "$W/root" "$W/bin"; mount -o loop "$W/img" "$W/k" || exit 1
trap 'umount "$W/root/home" "$W/root" 2>/dev/null; umount "$W/k"; echo "left: $W"' EXIT
D=$W/k/disk; mkdir -p "$D/krox" "$D/data/up/home/krox" "$D/data/up/etc" "$D/data/work" "$D/updates/0.6/root/usr" "$D/updates/0.7/root/usr" "$W/k/base/usr/bin" "$W/k/base/etc" "$W/k/base/home" "$W/k/top/usr"
echo 0.4 > "$D/krox/installed"; echo base > "$W/k/base/etc/conf"; echo base > "$W/k/base/etc/gone"; echo 0.7 > "$D/updates/current"; : > "$D/updates/previous"; echo six > "$D/updates/0.6/root/usr/v"; echo seven > "$D/updates/0.7/root/usr/v"
echo "my file" > "$D/data/up/home/krox/doc"
sed "s|/run/krox/disk|$D|g; s|/run/krox/top|$W/k/top|g; s|/run/krox/base|$W/k/base|g" image/files/etc/initramfs-tools/scripts/krox > "$W/layers.sh"
sed "s|/usr/share/krox/layers.sh|$W/layers.sh|; s|/run/krox/snap|$W/snap|g; s|systemctl start --no-block krox-back.service|true|; s|krox-snapcopy|$PWD/build/krox-snapcopy|g" image/files/usr/bin/krox-snap > "$W/bin/krox-snap"; chmod 755 "$W/bin/krox-snap"; sn() { DISPLAY= "$W/bin/krox-snap" "$@"; }
R=$W/root; boot() { umount "$R/home" "$R" 2>/dev/null; dash -c ". $W/layers.sh; krox_split; krox_time; low=$W/k/top:$W/k/base; krox_update; krox_compose $R" || echo "boot failed"; }
desktop() { echo 0 > "$D/time/starts"; sn auto >/dev/null; }
boot; ok "first start: own files are there" "$(cat $R/home/krox/doc)" "my file"; ok "they have their own layer now" "$(ls $D/data/up)" etc; ok "system from the packed part" "$(cat $R/etc/conf)" base; desktop; ok "a start that worked is kept" "$(sn list | cut -f2 | grep -c "^Sağlam açılış ")" 1
echo mine > "$R/etc/conf"; rm "$R/etc/gone"; mkdir "$R/opt"; head -c 30000000 /dev/urandom > "$R/opt/big"; ln -s big "$R/opt/link"; mkfifo "$R/opt/pipe"; chown 1000:1000 "$R/opt/big"; chmod 4750 "$R/opt/big"; python3 -c 'import os,sys; os.setxattr(sys.argv[1],"user.tag",b"red")' "$R/opt/big"
sn create "iki" > "$W/o"; ok "and says that it worked" $? 0; ok "made by hand" "$(cut -d, -f1 "$W/o")" "S created iki"; echo "    $(cat "$W/o")"; I=$(sn list | head -1 | cut -f1)
u0=$(df -Bk --output=used "$D" | tail -1); sn create "üç" > "$W/o"; echo "    $(cat "$W/o")"; ok "what did not change takes no room" "$(( ($(df -Bk --output=used "$D" | tail -1 | tr -dc 0-9) - ${u0//[^0-9]/}) < 1000 ))" 1
echo broken > "$R/etc/conf"; : > "$R/opt/big"; echo x > "$R/etc/gone"; echo "newer text" > "$R/home/krox/doc"; mkdir "$R/junk"; echo 0.6 > "$D/updates/current"
sn rollback "$I" >/dev/null; t0=$(date +%s%N); boot; t1=$(date +%s%N); echo "    layers changed and put together in $(( (t1 - t0) / 1000000 )) ms"
ok "back: the file as it was" "$(cat $R/etc/conf)" mine; ok "back: deleted stays deleted" "$(ls $R/etc/gone 2>&1 | grep -c 'No such')" 1; ok "back: 30 MB as they were, with rights, owner and tag" "$(stat -c '%s %a %u' $R/opt/big) $(python3 -c 'import os,sys; print(os.getxattr(sys.argv[1],"user.tag").decode())' $R/opt/big)" "30000000 4750 1000 red"; ok "back: links and pipes" "$(readlink $R/opt/link) $(stat -c %F $R/opt/pipe)" "big fifo"; ok "back: new things are gone" "$(ls -d $R/junk 2>/dev/null)" ""; ok "back: the version too" "$(cat $R/usr/v)" seven; ok "own files are not touched" "$(cat $R/home/krox/doc)" "newer text"
U=$(sn list | head -1 | cut -f1); ok "the way back is kept" "$(sn list | head -1 | grep -c 'Geri dönüş öncesi (geri alınan)')" 1; ok "raw list" "$(sn raw | wc -l) $(sn raw | cut -f6 | tr -d "\n" | tr -cd g)" "$(sn list | wc -l) g"; ok "a state in use cannot be deleted" "$(sn delete $I 2>&1)" "E this one is in use"
echo again > "$R/etc/conf"; sn create "dört" >/dev/null; F=$(sn list | head -1 | cut -f1); echo no > "$R/etc/conf"; sn rollback "$F" >/dev/null; boot; ok "a state on top of a state" "$(cat $R/etc/conf) $(stat -c %s $R/opt/big)" "again 30000000"
sn rollback "$U" >/dev/null; boot; ok "undoing the way back" "$(cat $R/etc/conf) $(stat -c %s $R/opt/big) $(ls -d $R/junk) $(cat $R/usr/v)" "broken 0 $R/junk six"
sn rollback "$I" all >/dev/null; boot; ok "all: own files go back too" "$(cat $R/home/krox/doc)" "my file"; ok "and the newer ones are kept" "$(cat $D/time/$(sn list | head -1 | cut -f1)/home/krox/doc)" "newer text"
desktop; echo killer > "$R/etc/conf"; boot; ok "breaks once: tried again" "$(cat $R/etc/conf)" killer; boot; ok "breaks twice" "$(cat $R/etc/conf)" killer; boot; ok "third start: the last good state by itself" "$(cat $R/etc/conf) $(ls $D/time/healed | wc -l)" "mine 1"; ok "own files stay" "$(cat $R/home/krox/doc)" "my file"
for i in 1 2 3 4 5 6 7 8 9; do echo $i > "$R/etc/n"; sleep 1.1; sn auto >/dev/null; done; ok "old automatic ones go" "$(( $(ls -d $D/time/*/auto $D/time/*/undo | wc -l) <= 10 ))" 1; ok "by hand ones stay" "$(sn list | grep -cE 'iki|üç|dört')" 3
ok "nonsense is refused" "$(sn rollback 999 2>&1; sn rollback ../x 2>&1; sn delete '' 2>&1)" "E no such state
E no such state
E no such state"
for i in $(seq 120); do sn create "z$i" >/dev/null; sn rollback "$(sn list | head -1 | cut -f1)" >/dev/null; boot; done 2>&1 | sort | uniq -c; ok "after 120 ways back in a row" "$(cat $R/etc/n 2>/dev/null) $(cat $R/home/krox/doc)" "9 my file"
exit $bad
