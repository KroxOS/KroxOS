#!/bin/bash
# The app loader: a normal life, and files made to get out of their folder.
set -u; cd "$(dirname "$0")/.."; B=$PWD/build; W=$(mktemp -d /tmp/krox-app.XXXXXX) || exit 1; export HOME=$W XDG_RUNTIME_DIR=$W; export PATH=$B:$PATH; unset DISPLAY; bad=0
ok() { if [ "$2" = "$3" ]; then echo "PASS $1"; else echo "FAIL $1: [$2] not [$3]"; bad=1; fi; }; k() { krox-app "$@" 2>&1; echo "=$?"; }
cp -r build/apps/hesap "$W/src"; ok "packs" "$(krox-app pack "$W/src" "$W/h.krx" | grep -c KB)" 1; ok "installs" "$(k install "$W/h.krx" | tail -1)" "=0"; ok "all of it in one folder" "$(cd "$W"; find Apps -type f | sort | tr '\n' ' ')" "Apps/hesap/app Apps/hesap/app.txt Apps/hesap/icon.svg "; ok "the same bytes" "$(cmp build/apps/hesap/app "$W/Apps/hesap/app" && echo yes)" yes; ok "it is listed" "$(krox-app list | grep -c '^hesap')" 1
ok "it is loaded and runs" "$(krox-app run hesap 2>&1)" "no screen: DISPLAY is not set"; echo mine > "$W/Apps/hesap/data/x"; sed -i 's/version=1.0/version=1.1/' "$W/src/app.txt"; krox-app pack "$W/src" "$W/h2.krx" >/dev/null; krox-app install "$W/h2.krx" >/dev/null; ok "a new version keeps the data" "$(cat "$W/Apps/hesap/data/x") $(krox-app info hesap | head -1)" "mine Hesap 1.1 (hesap)"; ok "no old folder stays" "$(ls -A "$W/Apps")" hesap
ok "removes" "$(k remove hesap | tail -1)" "=0"; ok "and nothing is left" "$(ls -A "$W/Apps"; find "$W" -name '*hesap*')" ""
O=$(mktemp -d /tmp/krox-ov.XXXXXX); mkdir "$O"/{l,u,m}; if mount -t tmpfs l "$O/l" 2>/dev/null && mount -t tmpfs u "$O/u" && mkdir "$O"/u/{a,b} && mount -t overlay o -o "lowerdir=$O/l,upperdir=$O/u/a,workdir=$O/u/b" "$O/m"; then ok "on a layered disk too" "$(HOME=$O/m; k install "$W/h.krx" | tail -1; k install "$W/h2.krx" | tail -1; ls -A "$O/m/Apps"; k remove hesap | tail -1; ls -A "$O/m/Apps")" "=0
=0
hesap
=0"; else echo "SKIP no layered disk here"; fi; umount "$O/m" "$O/l" "$O/u" 2>/dev/null
evil() { printf "$1" > "$W/e.krx"; k install "$W/e.krx" | tail -1; }; crc=$(python3 -c "import zlib; print('%08x' % zlib.crc32(b'hi'))"); for p in ../out /etc/out a/../../out .. a//b a/ $'a\tb'; do ok "path [$p]" "$(evil "KRX1\nFILE 644 2 $crc $p\n\nhi")" "=1"; done
ok "cut short" "$(head -c 5000 "$W/h.krx" > "$W/e2.krx"; k install "$W/e2.krx" | tail -1)" "=1"; python3 - "$W" <<'P'
import sys; w=sys.argv[1]; b=bytearray(open(w+'/h.krx','rb').read()); b[-300]^=1; open(w+'/e3.krx','wb').write(b)
P
ok "one bit wrong" "$(k install "$W/e3.krx" | tail -1)" "=1"; cp /usr/bin/true "$W/src/app"; ok "a foreign program" "$(k pack "$W/src" "$W/f.krx" | tail -1)" "=1"; cp build/apps/hesap/app "$W/src/app"; for id in krox-files ../x A 'a b' ''; do sed -i "s|^id=.*|id=$id|" "$W/src/app.txt"; ok "id [$id]" "$(k pack "$W/src" "$W/f.krx" | tail -1)" "=1"; done
sed -i "s|^id=.*|id=izin|; s|^caps=.*|caps=net,files:Documents,files:.ssh,files:../x,root|" "$W/src/app.txt"; krox-app pack "$W/src" "$W/i.krx" >/dev/null; ok "asks only for what exists" "$(printf 'h\nh\nh\nh\n' | krox-app install "$W/i.krx" 2>&1 | grep -o 'e/H' | wc -l)" 2
mkdir -p "$W/victim"; echo v > "$W/victim/f"; ln -s "$W/victim" "$W/Apps/link"; ok "a link is not followed" "$(k remove link | tail -1) $(cat "$W/victim/f")" "=1 v"; ok "nothing got out" "$(ls /tmp/out /etc/out "$W/out" 2>/dev/null; ls -A "$W/Apps" | tr '\n' ' ')" "izin link "; exit $bad
