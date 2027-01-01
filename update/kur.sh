#!/bin/bash
# KroxOS 0.4 -> güncelleme servisi. KroxOS'un içindeki Terminal'de:
#   curl -fsSL https://raw.githubusercontent.com/mostarbosna555-a11y/KroxOS/update/kur.sh | bash
set -u; [ "$(uname -s)" = Linux ] && grep -qs KroxOS /usr/lib/os-release || { echo "Bu, KroxOS'un içinde çalışır."; exit 1; }
[ -f /run/krox/disk/krox/installed ] || { echo "KroxOS henüz kurulu değil. Önce K menüsünden KroxOS'u kur."; exit 1; }
url=${KROX_UPDATE_URL:-https://raw.githubusercontent.com/mostarbosna555-a11y/KroxOS/update}; t=$(mktemp -d); trap 'rm -rf "${t:?}"' EXIT
curl -fsSL -o "$t/krox-update" "$url/krox-update" && curl -fsSL -o "$t/update.pub" "$url/update.pub" || { echo "İnternetten alınamadı, tekrar dene."; exit 1; }
chmod 755 "$t" "$t/krox-update"; export KROX_UPDATE_URL="$url"
r=$(bash "$t/krox-update" install | tr '\n' ' '); case $r in *"S done"*) echo "Tamam! Yeniden başlatınca yeni sürüm açılır." ;; *) echo "Olmadı (${r##*E }). Hiçbir şey değişmedi."; exit 1 ;; esac
