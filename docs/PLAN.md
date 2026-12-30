# KankaOS 0.1 plan
Constraints: values in DESIGN.md. C11, -Wall -Wextra clean. Tests: `make check` on Xvfb, `tests/boot.py` on QEMU.

1. **kanka-wm**: frames, move, resize, min/max/close, Alt+Tab, Alt+F4, fullscreen, EWMH client list,
   workarea. Test: real windows driven with xdotool; a client that dies or refuses to close must not hurt it.
2. **kanka-bar**: wallpaper, launcher (Super), window buttons, RAM, volume, network, clock.
   Consumes _NET_CLIENT_LIST / _NET_ACTIVE_WINDOW. Launcher reads .desktop files.
3. **kanka-run**: `pe_check(path)` -> kind (win64, win32, console, dos, arm, driver, broken). Unit tests on made files.
4. **Files, Terminal, Settings.** Test: open, rename, Trash; internal disks read-only.
5. **Image**: debootstrap -> squashfs -> GRUB ISO for BIOS and UEFI. Wine prefix made at build time.
6. **Boot test**: ISO in QEMU, RAM < 600 MB, Notepad++ by double-click, attached disk's hash unchanged.

Review focus: .exe path with spaces/Turkish letters; truncated .exe; a window that hangs on close;
screen size change; no network / no sound card.
