#!/bin/bash
# the antivirus with the real engine and a small set of signatures of our own: AV=folder made by image/50-av.sh
cd "$(dirname "$0")/.."; AV=${AV:-/home/claude/build/av}; [ -x "$AV/usr/lib/krox/av/clamscan" ] || { echo "SKIP no engine"; exit 0; }; H=$(mktemp -d /tmp/krox-av-test.XXXXXX); bad=0; ok() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; bad=1; fi; }
export HOME=$H KROX_AV_ENGINE=$AV/usr/lib/krox/av KROX_AV_RAM=10 PATH=$PWD/image/files/usr/bin:$PWD/build:$AV/usr/bin:$PATH; mkdir -p "$H/Downloads" "$H/Desktop" "$H/Documents" "$H/.cache" "$H/bin"
printf '#!/bin/sh\necho "$@" >> %s/said\n' "$H" > "$H/bin/krox-say"; chmod 755 "$H/bin/krox-say"; PATH=$H/bin:$PATH
krox-av status | grep -q "^engine 1" ; ok "the engine says its version" $?; krox-av status | grep -qx "db none"; ok "without signatures it says so" $?; krox-av scan quick | grep -qx "E nodb"; ok "and does not claim to have looked" $?
printf 'Eicar-Test:0:*:%s\n' "$(printf '%s' 'X5O!P%@AP[4\PZX54(P^)7CC)7}$EICAR-' 'STANDARD-ANTIVIRUS-TEST-FILE!$H+H*' | od -An -tx1 | tr -d ' \n')" > "$H/.local/share/krox/av/db/test.ndb"
bait() { printf '%s' 'X5O!P%@AP[4\PZX54(P^)7CC)7}$EICAR-' 'STANDARD-ANTIVIRUS-TEST-FILE!$H+H*' > "$1"; }
echo temiz > "$H/Documents/ödev çok önemli.txt"; bait "$H/Downloads/bedava oyun.exe"; (cd "$H/Downloads"; bait ic.com; zip -q paket.zip ic.com; unlink ic.com); head -c 300000 /dev/urandom > "$H/Downloads/temiz.bin"
o=$(krox-av scan quick); echo "$o" | grep -qx "S 4 2"; ok "finds two in four, one of them inside a zip" $?; [ ! -e "$H/Downloads/bedava oyun.exe" ] && [ -f "$H/Documents/ödev çok önemli.txt" ]; ok "takes only what is bad" $?
[ "$(krox-av list | wc -l)" = 2 ] && krox-av list | grep -q "bedava oyun.exe"; ok "the quarantine knows where it came from" $?; [ "$(stat -c %a "$H"/.local/share/krox/av/quarantine/*.bad | sort -u)" = 0 ]; ok "nobody can open it there" $?
i=$(krox-av list | grep bedava | cut -f1); f=$(krox-av restore "$i"); [ -f "$f" ] && [ "$(krox-av list | wc -l)" = 1 ]; ok "gives it back when asked" $?
krox-av gate "$f"; ok "what the person gave back is not taken again" $?; bait "$H/Downloads/yeni.exe"; krox-av gate "$H/Downloads/yeni.exe" >/dev/null; [ $? = 1 ] && [ ! -e "$H/Downloads/yeni.exe" ]; ok "a bad program is stopped before it starts" $?
krox-av gate "$H/Downloads/temiz.bin"; a=$(date +%s%N); krox-av gate "$H/Downloads/temiz.bin"; r=$?; t=$(( ($(date +%s%N) - a) / 1000000 )); [ $r = 0 ] && [ $t -lt 100 ]; ok "a clean one waits only once ($t ms after that)" $?
krox-av delete "$(krox-av list | head -1 | cut -f1)"; [ "$(krox-av list | wc -l)" = 1 ]; ok "deletes when asked" $?; krox-av delete "../../x"; [ $? = 1 ]; ok "takes no odd names" $?
setsid krox-av watch & w=$!; sleep 1; bait "$H/Downloads/gelen.exe.part"; mv "$H/Downloads/gelen.exe.part" "$H/Downloads/gelen.exe"; for _ in $(seq 40); do [ -s "$H/said" ] && break; sleep .3; done; grep -q "gelen.exe" "$H/said" && [ ! -e "$H/Downloads/gelen.exe" ]; ok "a download is caught by itself" $?
krox-av auto off; : > "$H/said"; bait "$H/Downloads/kapali.exe"; sleep 5; [ -f "$H/Downloads/kapali.exe" ] && krox-av status | grep -qx "auto off"; ok "switched off it leaves things alone" $?; kill -- -$w 2>/dev/null
case $H in /tmp/krox-av-test.*) chmod -R u+rw "$H"; rm -rf "${H:?}" ;; esac; exit $bad
