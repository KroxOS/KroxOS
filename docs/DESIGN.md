# KankaOS 0.1 design (approved 2026-12-30)

**Why:** an OS that is BOLSNAK's own, runs normal .exe files, and does not waste RAM.

**Must**
1. Under 600 MB used at idle on the desktop. Over that is a bug. The bar always shows the number.
2. Double-click an .exe and it opens. If it can't, a window says why in plain words.
3. Desktop within 10 s of the kernel starting, on an SSD.
4. Its own look: black and red, everything cut on one diagonal. Not Windows, macOS or KDE.
5. Runs from USB or QEMU without writing to the computer's disks. Internal disks are never mounted
   by themselves, and when opened by hand they open read-only.

**Not in 0.1:** installer, own kernel (stage 2), app store, browser, strict anti-cheat games.

**Approaches:** (a) Linux + Wine + own desktop: picked, only one that runs real .exe files soon.
(b) own kernel first: months before anything shows. (c) ReactOS fork: older apps, weak drivers.

**How**
- Base: Ubuntu 24.04 packages, minimal, live squashfs + RAM overlay (live-boot).
- X11 rather than Wayland: Wine is most solid there, and it costs less RAM.
- `kanka-wm` window manager and `kanka-bar` bar + launcher + wallpaper: C, Xlib, cairo.
  Separate processes that talk only through EWMH, each restarted if it dies.
- `kanka-files`, `kanka-term`, `kanka-settings`: C, GTK3; use memory only while open.
- `kanka-run`: reads the .exe header, refuses clearly or starts Wine. DXVK/VKD3D when the
  graphics card has Vulkan, else Wine's own DirectX.
