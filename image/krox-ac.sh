#!/bin/bash
# KroxOS @V@'ü sanal makinede açar. Parçaların olduğu klasörde:   bash krox-ac.sh
#   bash krox-ac.sh cd    kurulu olsa bile kurulum diskinden açar (güncelleme için)
#   bash krox-ac.sh gpu   ekran kartı hızlandırmasını dener
# Bilgisayarındaki disklere dokunmaz. Sadece bu klasöre iki dosya yazar: kroxos-@V@.iso ve krox-disk.img (sanal disk).
cd "$(dirname "$(readlink -f "$0")")" || exit 1
iso=kroxos-@V@.iso; toplam=@SHA@; disk=krox-disk.img; cd=; gpu=
for a in "$@"; do case $a in cd) cd=1;; gpu) gpu=1;; *) echo "Bilmediğim seçenek: $a (cd ya da gpu olabilir)"; exit 1;; esac; done
command -v qemu-system-x86_64 >/dev/null || { echo "QEMU yok. Şunu çalıştır: sudo apt install qemu-system-x86 qemu-system-gui"; exit 1; }
# sihirbaz işini bitirince diskin başına açılış kodunu yazar; kod varsa KroxOS kuruludur
kurulu=; [ -f "$disk" ] && [ "$(head -c 440 "$disk" | tr -d '\0' | wc -c)" -gt 0 ] && kurulu=1
if [ -z "$kurulu" ] || [ -n "$cd" ]; then
    if [ ! -f "$iso" ]; then
        for i in $(seq 0 @LAST@); do [ -f "$iso.part$i" ] || { echo "Eksik parça: $iso.part$i (hepsi aynı klasörde olmalı)"; exit 1; }; done
        echo "Parçalar birleştiriliyor..."; cat "$iso".part[0-@LAST@] > "$iso.yarim" || { echo "Yazılamadı. Diskte 2,6 GB boş yer lazım."; rm -f "$iso.yarim"; exit 1; }
        echo "Kontrol ediliyor..."; [ "$(sha256sum "$iso.yarim" | cut -d' ' -f1)" = "$toplam" ] || { echo "Dosya bozuk inmiş. Parçaları tekrar indir."; rm -f "$iso.yarim"; exit 1; }
        mv "$iso.yarim" "$iso"; echo "Tamam. İstersen .part dosyalarını silebilirsin."
    fi
    if [ ! -f "$disk" ]; then
        bos=$(df -Pk . | awk 'END { print int($4 / 1048576) }')
        if [ "$bos" -lt 6 ]; then echo "Bu diskte $bos GB yer kalmış; kurulum için 6 GB lazım. KroxOS kurulmadan açılıyor."
        elif truncate -s 40G "$disk" 2>/dev/null; then echo "Sanal disk hazır: $disk (40 GB görünür ama şu an yer kaplamaz)"
        else rm -f "$disk"; echo "Buraya sanal disk konamadı (USB bellek olabilir). KroxOS kurulmadan açılıyor."; fi
    fi
fi
if [ -r /dev/kvm ] && [ -w /dev/kvm ]; then hiz=(-enable-kvm -cpu host -smp 4)
else hiz=(-cpu max,smap=off -smp 4); echo "DİKKAT: hızlandırma (KVM) kapalı, çok yavaş olur. Açmak için: sudo adduser $USER kvm   sonra oturumu kapatıp aç."; fi
sesler=$(qemu-system-x86_64 -audiodev help 2>/dev/null); ses=none; for s in pa pipewire; do grep -qx "$s" <<<"$sesler" && ses=$s; done
ekran=(-vga virtio); [ -n "$gpu" ] && ekran=(-device virtio-vga-gl -display gtk,gl=on)
diskler=(); [ -n "$cd" ] && diskler=(-smbios type=1,family=krox-cd)      # açılış menüsüne "diskten değil, CD'den" der
if [ -z "$kurulu" ] || [ -n "$cd" ]; then diskler+=(-drive file="$iso",format=raw,if=none,id=os,readonly=on -device virtio-blk-pci,drive=os,bootindex=0); fi
[ -f "$disk" ] && diskler+=(-drive file="$disk",format=raw,if=none,id=kd,discard=unmap,detect-zeroes=unmap -device virtio-blk-pci,drive=kd,serial=KROXDISK,bootindex=1)
yama=; [ -d yama ] && yama=,tftp=yama          # küçük düzeltmeler: KroxOS onları bu klasörden okur (sadece okur)
exec qemu-system-x86_64 -name KroxOS -M q35 "${hiz[@]}" -m "${RAM:-4096}" "${ekran[@]}" "${diskler[@]}" \
    -nic "user,model=virtio-net-pci$yama" -usb -device usb-tablet -audiodev "$ses,id=a" -device intel-hda -device hda-duplex,audiodev=a
