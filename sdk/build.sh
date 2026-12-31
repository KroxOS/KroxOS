#!/bin/sh
# build.sh FOLDER : builds FOLDER/app.c into FOLDER/app and packs FOLDER/app.txt, icon.svg and app into ID-VERSION.krx
# Needs gcc or clang on any x86-64 Linux; no library, no header but krox.h.
set -e; d=${1:?which folder?}; CC=${CC:-cc}
$CC -std=gnu11 -O2 -Wall -Wextra -Wno-misleading-indentation -Wno-unused-function -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables -fno-pic -fno-builtin -static -no-pie -nostdlib -Wl,-z,noseparate-code,-z,noexecstack,--build-id=none -s -I "$(dirname "$0")" -o "$d/app" "$d/app.c" $($CC -print-libgcc-file-name)
if command -v krox-app >/dev/null; then krox-app pack "$d"; else echo "$d/app"; fi
