# The Krox kernel
Written from scratch, no Linux code. x86_64, up to 16 processors, started by GRUB (multiboot2) with BIOS or UEFI.
It has its own TCP/IP and runs the Brave browser. It answers the same calls as Linux, so ready-made programs run on it unchanged: the X server, our desktop, and Wine for 64-bit and 32-bit Windows programs.

It writes to one disk only: the KroxOS disk, found by its serial KROXDISK, and there only into `/krox/store`, a log that the Linux line takes over
into the home folder (`store.c`, `save.h`, `src/tools/store.c`). Everything else is only read: virtio disks, SATA CD drives and USB sticks (FAT32). Files come page by page when they are
needed; pages nobody uses are dropped when memory is short, and read again later. The desktop uses about 40 MB (50 on a machine with 4 GB).

| File | What is in it |
|---|---|
| boot.S, main.c | start, interrupts, clock |
| mm.c | memory, copy on write, what happens when memory is full |
| sched.c, sig.c, exec.c | programs, threads, signals, starting files |
| smp.c | several processors: one big lock for the kernel, programs run side by side |
| acpi.c | switching off, restarting, the list of processors |
| fs.c, mkimg.py | files, and the packer of the system image |
| dev.c | screen, terminals, keyboard, mouse |
| ipc.c | pipes, sockets, epoll, futex, timers |
| disk.c, store.c, save.h | reading disks, and the log that keeps your files |
| sound.c | sound (Intel HDA), and mixing several programs |
| box.c, ghost.c | limits and rights of an app, and apps that leave no trace |
| net.c | network cards (virtio, Intel e1000/e1000e), ARP, IP, UDP, TCP, DHCP |
| usb.c | USB 3 controllers (xHCI): keyboards, mice, tablets, hubs, sticks, network over USB (RNDIS, CDC ethernet), plugging in and out |
| guard.c | random numbers, and what keeps the kernel's memory apart from programs |
| procfs.c, sys.c | /proc, and the table of calls |

Missing: Wi-Fi, IPv6, microphone, writing to USB sticks, other USB devices than those above, USB controllers older than xHCI, graphics cards, native 32-bit Linux programs, disks other than the kinds above.

Build: `make kernel`, then `image/42-kernel-image.sh` packs the system for it.

Security tests: `tests/hole_test.c` (every hole that was found), `tests/guard_test.c`, `tests/fuzz.c`, and `guardtest=1..8` on the start line. Missing: page table isolation against Meltdown, a kernel address that changes, seccomp, namespaces.

Brave runs without its sandbox here, because the kernel has no namespaces or seccomp yet. Do not use it for accounts that matter.

Test options for the start line: `cpus=N` (uses at most N processors), `usbcfg=N` (takes another configuration of a USB device), `serial`, `text`, `netdrop=N` (loses one packet in N), `errs=1` (shows failing calls), `trace=NAME`.
