#!/bin/bash
# Krox ile Linux arasindaki farki arar: karti birkac ayri yolla baslatir, hangisinde bozuldugunu yazar. Sifre (ag) istemez, diske dokunmaz.
I=$(xdg-user-dir DOWNLOAD 2>/dev/null); [ -d "$I" ] || I=~; K="$I/krox-bul.txt"; D=$(dirname "$(readlink -f "$0")"); cp "$D/krox-wifi" /tmp/krox-wifi && chmod +x /tmp/krox-wifi || exit 1
echo "Wi-Fi bir iki dakika kesilecek, sonra geri gelecek."; sudo -v || exit 1
dene() { ad=$1; shift; echo "== $ad"; sudo env "$@" timeout -s INT -k 10 60 /tmp/krox-wifi scan 2>&1 | grep -v "fw PC" | grep -E "^way|^1\.|^2\.|^3\.|^result|error|fail|memory" | head -12; sleep 2; }
{ date; dene "1 her zamanki" KROX_MODE=1; dene "2 uzun ayarlar yok" KROX_MODE=1 KROX_NOEXT=1; dene "3 alcak adres, kucuk bellek" KROX_MODE=1 KROX_IOVA=0x17ce000 KROX_ARENA=16; dene "4 kisa paket" KROX_MODE=3; dene "5 sifirlamadan" KROX_MODE=0; dene "6 onbellek elle" KROX_MODE=9; dene "7 hepsi birden" KROX_MODE=2 KROX_NOEXT=1 KROX_IOVA=0x17ce000 KROX_ARENA=16; sudo lspci -vvv -s 01:00.0; sudo lspci -vvv -s 00:1c.0; sudo dmesg | grep -iE "01:00.0|1c.0|15\.1|payload" | head -30; sudo cat /proc/iomem | grep -v "^  " | head -60; } 2>&1 | tee "$K" | grep -E "^==|^result|^2\."
echo; echo "Bitti. Claude'a 'tamam' yaz."
