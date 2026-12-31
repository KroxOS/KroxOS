#!/bin/bash
# 42-kernel-image.sh ROOT EXTRA WORK OUT : the system image that the Krox kernel starts with.
set -e; cd "$(dirname "$0")"; ROOT=$1 EXTRA=$2 WORK=$3 OUT=$4; : "${ROOT:?}" "${EXTRA:?}" "${WORK:?}" "${OUT:?}"
[ -e "$WORK" ] && { echo "$WORK exists already" >&2; exit 1; }
python3 40-kernel-root.py "$ROOT" "$EXTRA" "$WORK"
python3 41-kernel-wine.py "$ROOT" "$WORK" kernel-wine.list
python3 ../kernel/mkimg.py "$WORK" "$OUT" "${OUT%.img}.idx"
