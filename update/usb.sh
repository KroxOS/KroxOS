#!/bin/bash
# On a KroxOS that runs from a USB stick, in its Terminal:
#   curl -fsSL https://raw.githubusercontent.com/mostarbosna555-a11y/KroxOS/update/usb.sh | bash
# Brings the stick to the newest version and makes it keep your files. Only the stick KroxOS was started from is written.
set -u; export LC_ALL=C.UTF-8 PATH=/usr/sbin:/usr/bin:/sbin:/bin; url=${KROX_UPDATE_URL:-https://raw.githubusercontent.com/mostarbosna555-a11y/KroxOS/update}; C=/run/krox/cd
main() {
    [ "$(stat -f -c %T $C 2>/dev/null)" = msdos ] && [ -f $C/live/filesystem.squashfs ] || { echo "Bu KroxOS bir USB bellekten çalışmıyor. Kuruluysa Ayarlar > Güncelleme yeter."; exit 1; }
    [ -f /run/krox/disk/krox/usb ] && { echo "Bu USB zaten saklıyor. Ayarlar > Güncelleme yeter."; exit 0; }
    T=$(mktemp -d /tmp/krox-usb.XXXXXX) || exit 1; cd "$T" || exit 1; echo "İndiriliyor..."
    curl -fsSL --connect-timeout 15 -o usb.index "$url/usb.index" && curl -fsSL --connect-timeout 15 -o usb.index.sig "$url/usb.index.sig" || { echo "İnternet yok ya da sayfa cevap vermiyor."; exit 1; }
    openssl pkeyutl -verify -pubin -inkey /usr/share/krox/update.pub -rawin -in usb.index -sigfile usb.index.sig >/dev/null 2>&1 || { echo "İmza tutmuyor, hiçbir şey değişmedi."; exit 1; }
    f=$(sed -n 's/^file=//p' usb.index); [[ $f =~ ^[a-z0-9.-]+$ ]] && curl -fL --connect-timeout 15 -# -o pack "$url/$f" && echo "$(sed -n 's/^sha256=//p' usb.index)  pack" | sha256sum -c --quiet >/dev/null 2>&1 || { echo "Dosya eksik indi, hiçbir şey değişmedi. Tekrar dene."; exit 1; }
    mkdir s && tar --zstd -xf pack -C s && [ -f s/live/krox.squashfs ] || { echo "Paket açılamadı."; exit 1; }
    echo "USB'ye yazılıyor, çıkarma..."; sudo mount -o remount,rw $C || { echo "USB'ye yazılamıyor."; exit 1; }
    for x in live/krox.squashfs live/initrd-krox.img krox/kernel krox/extra.img boot/grub/grub.cfg; do sudo cp "s/$x" "$C/$x.new" && sync && cmp -s "s/$x" "$C/$x.new" || { echo "USB'ye yazılamadı: $x"; exit 1; }; done     # all of them beside first
    for x in live/krox.squashfs live/initrd-krox.img krox/kernel krox/extra.img boot/grub/grub.cfg; do sudo mv -f "$C/$x.new" "$C/$x"; done; sync; echo "KroxOS $(sed -n 's/^version=//p' usb.index) USB'de."
    echo "Dosyaların için yer açılıyor (en çok 4 GB, belleğine göre 5-15 dakika). USB'yi çıkarma."; r=; while read -r a b; do case $a in P) printf '\r  %%%s ' "$b" ;; S|E) r=$a$b ;; esac; done < <(sudo bash s/krox-usb keep); echo
    case $r in Sdone) echo "Bitti. Yeniden başlat, USB'yi seç: bundan sonra yaptıkların silinmez." ;; Eroom) echo "1.3 hazır ama USB'de dosyaların için yer yok (en az 2 GB boş olmalı)." ;; *) echo "Yeni sürüm hazır ama yer açılamadı ($r). Yeniden başlatıp Ayarlar > Depolama'dan dene." ;; esac
}
main
