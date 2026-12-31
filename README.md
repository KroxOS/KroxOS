# KroxOS 0.2

A small, fast desktop system that opens normal Windows .exe files. The window manager, bar, launcher,
Files, Terminal, Settings and the .exe runner are our own C code (`src/`). Web is GNOME Web. Under them: the Linux kernel,
Wine, DXVK and VKD3D, and Ubuntu 24.04 packages.

## Try it without touching the computer (do this first)
    sudo apt install qemu-system-x86
    qemu-system-x86_64 -enable-kvm -cpu host -smp 4 -m 4G -usb -device usb-tablet -cdrom kroxos-0.2.iso
Keep `-enable-kvm`: without it some QEMU versions have a bug that stops every .exe.

## On a real computer
Write the .iso to an empty USB stick with GNOME Disks ("Restore Disk Image") or balenaEtcher.
**That stick is erased, so check twice that you picked the stick.** Then start the computer from it.
Nothing is installed. Disks inside the computer are locked read-only by the kernel (`image/files/etc/udev/rules.d`).
Started from the disc, everything you save is gone after a restart. The installer (krox-setup, krox-install) puts KroxOS on the virtual disk that
`krox-ac.sh` makes; from then on files stay. It takes only an empty virtio disk with the serial KROXDISK, so no real disk can be chosen.

## Keys
Super: apps. Super+E: Files. Super+T: Terminal. Super+arrows: maximize, halves. Alt+Tab. Super+Esc: kill a frozen program.
Super+Space: TR/US.

## Build (Ubuntu 24.04, as root, best in a VM)
    debootstrap --variant=minbase --components=main,restricted,universe,multiverse noble root http://archive.ubuntu.com/ubuntu
    image/10-packages.sh root && image/20-configure.sh root downloads && image/30-iso.sh root downloads kroxos.iso
The first image takes a minute or two. After a change in `src/` or `image/files/`, run only the last
command (`30-iso.sh`): the big part is kept in `base.squashfs`, so it takes seconds.
`downloads/` holds npp.zip (Notepad++ 8.7.5), dxvk.tar.gz (2.5.3), vkd3d.tar.zst (2.14.1), mono.tar.xz (wine-mono 8.1.0),
and `sb/` (shim-signed and grub-efi-amd64-signed, unpacked). Tests: `make check`, `tests/test_boot.py ISO DISK`.

Our own kernel is in `kernel/`, see `kernel/README.md`.
