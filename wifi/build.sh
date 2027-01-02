#!/bin/bash
# build.sh : the driver as a program
cd "$(dirname "$0")"; B=${B:-../build/wifi}; mkdir -p ${B}; CF="${SAN:-} -std=gnu11 -O2 -g -Icompat -Irtw89 -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-address-of-packed-member -Wno-missing-field-initializers -fno-strict-aliasing -fwrapv"
for f in rtw89/*.c; do o=${B}/$(basename $f .c).o; [ "$o" -nt "$f" ] && [ "$o" -nt compat/mac80211.h ] && [ "$o" -nt compat/all.h ] && [ "$o" -nt compat/pci.h ] && [ "$o" -nt compat/net.h ] && continue; gcc $CF -c $f -o $o 2>> /tmp/wb.log || echo "HATA $f"; done
for f in loop host net80211 join crypt selftest serve absent krox-wifi ${TESTAP:+testap}; do gcc -std=gnu11 -D_GNU_SOURCE -O2 -g -I. -Irtw89 -Icompat -Wall -Wextra -Wno-unused-function -Wno-sign-compare -Wno-missing-field-initializers -Wno-format-truncation -fno-strict-aliasing -Wno-misleading-indentation ${TESTAP:+-DTESTAP} ${SAN:-} -c $f.c -o ${B}/$f.o || exit 1; done
gcc ${SAN:-} -o ${B}.out ${B}/*.o ${TESTAP:+-lcrypto} && ls -la ${B}.out
