[ -f ~/.bashrc ] && . ~/.bashrc
if [ -z "$DISPLAY" ] && [ "$(tty)" = /dev/tty1 ]; then
    s=$(date +%s)
    startx /usr/bin/kanka-session -- vt1 -nolisten tcp > ~/.kanka-x.log 2>&1
    if [ $(( $(date +%s) - s )) -lt 8 ]; then
        echo "The desktop did not start. Restart and pick \"Safe graphics\" in the first menu."
        echo "Details: less ~/.local/share/xorg/Xorg.0.log   Restart: sudo reboot"
    else exit; fi
fi
