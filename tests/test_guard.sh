#!/bin/bash
# The guard in a virtual screen: what falls comes back, nothing is brought back that was meant to end.
set -u; cd "$(dirname "$0")/.."; W=$(mktemp -d /tmp/krox-guard.XXXXXX) || exit 1; export HOME=$W XDG_RUNTIME_DIR=$W DISPLAY=:77 GDK_BACKEND=x11 PATH=$PWD/build:$PATH; bad=0; [ -e build/krox-say ] || ln -s krox-do build/krox-say
ok() { if [ "$2" = "$3" ]; then echo "PASS $1"; else echo "FAIL $1: [$2] not [$3]"; bad=1; fi; }
Xvfb :77 -screen 0 1280x800x24 >/dev/null 2>&1 & X=$!; sleep 1; { until krox-guard run 2>>$W/err; do :; done; } & sleep 2.5
n() { sleep .4; ps -C "$1" -o stat= | grep -vc Z; }
for p in compositor windows shell; do krox-guard crash-test $p | tee $W/o | tail -1; ok "$p comes back" "$(tail -1 $W/o | grep -c "geri geldi\|back after")" 1; sleep .3; done
mkdir $W/klasör\ bir; krox-files "$W/klasör bir" & sleep 4; krox-guard crash-test files | tail -1; sleep 1; ok "the file manager in its folder" "$(xdotool search --name '^klasör bir$' | wc -l)" 1
krox-guard crash-test guard | tail -1; sleep 2.2; ok "a new guard, the old desktop" "$(n krox-wm; n krox-comp; n krox-bar)" "1
1
1"; krox-guard crash-test compositor | tail -1; ok "and it looks after it" "$(n krox-comp)" 1
krox-guard crash-test windows hang | tail -1; ok "one that hangs is replaced" "$(n krox-wm)" 1
F=$(pgrep -x krox-files); krox-box $F kill; sleep 1.5; ok "what the person ends stays away" "$(pgrep -xc krox-files)" 0; sleep 3
for i in 1 2 3 4 5 6 7 8; do pkill -SEGV -x krox-comp; sleep .15; done; t=$(date +%s%N); sleep 6; ok "one that falls over and over" "$(n krox-comp)" 1; ok "costs nothing meanwhile" "$(( $(ps -o cputimes= -C krox-guard | head -1) < 2 ))" 1
krox-guard allow 'x.exe' 'files:Documents'; krox-guard refuse 'x.exe' net; ok "rights are kept" "$(krox-guard rights | wc -l)" 2; ok "nonsense is not" "$(krox-guard allow a 'files:../..'; echo $?)" 1
xwd -root -silent 2>/dev/null | convert xwd:- $W/shot.png 2>/dev/null; cp $W/shot.png /tmp/guard.png; cat $W/krox-healed; cat $W/err; kill $X; sleep 1.5; ok "all ends with the screen" "$(for p in wm bar comp guard; do n krox-$p; done | sort -u)" 0; exit $bad
