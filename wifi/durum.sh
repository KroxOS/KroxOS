#!/bin/bash
# Kartin calistigi haldeki durumunu yazar (krox-durum.bin), sonra Krox'taki haliyle karsilastirmak icin. Ag sifresi istemez, diske dokunmaz.
I=$(xdg-user-dir DOWNLOAD 2>/dev/null); [ -d "$I" ] || I=~; D=$(dirname "$(readlink -f "$0")"); cp "$D/krox-wifi" /tmp/krox-wifi && chmod +x /tmp/krox-wifi || exit 1
echo "Wi-Fi yarim dakika kesilecek, sonra geri gelecek."; sudo -v || exit 1
sudo env KROX_MODE=1 KROX_SAVE=/tmp/krox-durum.bin timeout -s INT -k 10 60 /tmp/krox-wifi scan 2>&1 | tee "$I/krox-durum.txt" | grep -E "cut|^1\.|^2\.|^result"
sudo cp /tmp/krox-durum.bin "$I/krox-durum.bin" && sudo chown "$(id -u):$(id -g)" "$I/krox-durum.bin" && echo "Bitti. Claude'a 'tamam' yaz."
