#!/bin/bash
# Kanit: kartin guvenlik ayari bilerek bozulunca Krox'taki hata cikiyor mu, duzeltilince gidiyor mu. Ag sifresi istemez, diske dokunmaz.
I=$(xdg-user-dir DOWNLOAD 2>/dev/null); [ -d "$I" ] || I=~; K="$I/krox-kanit.txt"; D=$(dirname "$(readlink -f "$0")"); cp "$D/krox-wifi" /tmp/krox-wifi && chmod +x /tmp/krox-wifi || exit 1
echo "Wi-Fi bir dakika kesilecek, sonra geri gelecek."; sudo -v || exit 1; : > "$K"
dene() { echo "== $2" | tee -a "$K"; sudo env KROX_MODE=1 KROX_LOCK=$1 timeout -s INT -k 10 60 /tmp/krox-wifi scan > /tmp/krox-k.txt 2>&1; cat /tmp/krox-k.txt >> "$K"; grep -q "^result: everything works" /tmp/krox-k.txt && echo "   kart calisti" || { echo "   kart acilmadi: $(grep -m1 -oE 'fw [a-z]+ fail|fw unexpected.*|ready' /tmp/krox-k.txt)"; }; sleep 2; }
dene 0 "ayar bozuk (0)"; dene 1 "ayar bozuk (1)"; dene 3 "ayar bozuk (3)"; dene 2 "ayar duzgun (yeni Krox)"
echo; echo "Bitti. Claude'a 'tamam' yaz."
