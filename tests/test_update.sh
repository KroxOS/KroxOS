#!/bin/bash
# The update service on a make-believe disk: good, damaged, falsified, older and withdrawn packages. As root.
set -u; cd "$(dirname "$0")/.."; W=$(mktemp -d); trap 'rm -rf "${W:?}"' EXIT; bad=0; mkdir -p /run/krox
ok() { if [ "$2" = "$3" ]; then echo "PASS $1"; else echo "FAIL $1: '$2' is not '$3'"; bad=1; fi; }
openssl genpkey -algorithm ed25519 -out $W/k.pem; openssl genpkey -algorithm ed25519 -out $W/other.pem; mkdir -p $W/t $W/s; cp image/files/usr/bin/krox-update $W/t/; openssl pkey -in $W/k.pem -pubout -out $W/t/update.pub
pack() { # VERSION KEY BASE
    mkdir -p $W/p/root/usr/bin $W/p/root/usr/share/krox; cp image/files/usr/bin/krox-update $W/p/root/usr/bin/; echo $1 > $W/p/root/usr/share/krox/version; echo "kernel $1" > $W/p/kernel; echo menu $1 > $W/p/grub.cfg
    tar -C $W/p --zstd -cf $W/s/krox-$1.tar.zst .; printf 'version=%s\nbase=%s\nfile=krox-%s.tar.zst\nsize=%s\nsha256=%s\ntr=yeni\nen=new\n' $1 $3 $1 $(stat -c %s $W/s/krox-$1.tar.zst) $(sha256sum $W/s/krox-$1.tar.zst | cut -d' ' -f1) > $W/s/index; openssl pkeyutl -sign -inkey $2 -rawin -in $W/s/index -out $W/s/index.sig; }
D=$W/d; mkdir -p $D/krox $D/live $D/boot/grub $D/data/up; echo 0.4 > $D/krox/installed; echo "kernel 0.4" > $D/krox/kernel; echo menu > $D/boot/grub/grub.cfg
export KROX_DISK=$D KROX_UPDATE_URL=file://$W/s; u() { bash $W/t/krox-update "$@" 2>/dev/null; }
pack 0.4.1 $W/k.pem 0.4
ok "a new version is seen" "$(u check | head -1 | cut -d' ' -f1,2)" "new 0.4.1"; ok "with its notes" "$(u check | sed -n 2p)" "tr yeni"
ok "it installs" "$(u install | tail -1)" "S done"; ok "and is current" "$(cat $D/updates/current)" 0.4.1; ok "the kernel is changed" "$(cat $D/krox/kernel)" "kernel 0.4.1"; ok "the old kernel is kept" "$(cat $D/krox/kernel.old)" "kernel 0.4"; ok "it is on trial" "$(cat $D/updates/trial)" 0; ok "then it waits for a restart" "$(u check | head -1)" "ready 0.4.1"
u started; ok "the desktop came up" "$(ls $D/updates/trial 2>/dev/null)" ""; echo 0.4.1 > $W/t/version; ok "nothing newer" "$(u check | head -1)" none
pack 0.4.2 $W/other.pem 0.4; ok "a stranger's signature is refused" "$(u install)" "E signature"; ok "and said so" "$(u check)" "E signature"
pack 0.4.2 $W/k.pem 0.4; printf x >> $W/s/krox-0.4.2.tar.zst; ok "a damaged package is refused" "$(u install | tail -1)" "E signature"
pack 0.4.2 $W/k.pem 0.4; sed -i 's/0.4.2/0.4.3/' $W/s/index; ok "a changed list is refused" "$(u install)" "E signature"
pack 0.4.0 $W/k.pem 0.4; ok "no way back to an older one" "$(u install)" "S done"; ok "still current" "$(cat $D/updates/current)" 0.4.1
pack 0.6.1 $W/k.pem 0.6; ok "needs another disc" "$(u install)" "E base"
rm $W/s/index; ok "no page, no harm" "$(u install)" "E offline"
pack 0.4.2 $W/k.pem 0.4; ok "the next one installs" "$(u install | tail -1)" "S done"; ok "the one before is kept" "$(cat $D/updates/previous; ls $D/updates | grep -c '^0')" "0.4.1
2"
# the start-up side: two starts without a desktop, then the old one again
sed -n '/^krox_update()/,/^}/p' image/files/etc/initramfs-tools/scripts/krox | sed "s|/run/krox/disk|$D|g" > $W/boot.sh; b() { sh -c ". $W/boot.sh; low=base; krox_update; echo \$low"; }
mkdir -p $D/data/up/usr/bin; touch $D/data/up/usr/bin/krox-comp
ok "first start: the new one" "$(b)" "$D/updates/0.4.2/root:base"; ok "hand-made copies are gone" "$(ls $D/data/up/usr/bin)" ""; ok "second start: once more" "$(b)" "$D/updates/0.4.2/root:base"; ok "third start: the one before" "$(b)" "$D/updates/0.4.1/root:base"; ok "it is remembered" "$(cat $D/updates/bad)" 0.4.2; ok "and not offered again" "$(u check | head -1)" none
u back; ok "back by hand to the plain system" "$(b)" base
exit $bad
