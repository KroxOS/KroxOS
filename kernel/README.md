# The Krox kernel
Written from scratch, no Linux code. x86_64, one processor, started by GRUB (multiboot2) with BIOS or UEFI.
It has its own TCP/IP and runs the Brave browser. It answers the same calls as Linux, so ready-made programs run on it unchanged: the X server, our desktop, and Wine for 64-bit and 32-bit Windows programs.

It writes to one disk only: the KroxOS disk, found by its serial KROXDISK, and there only into `/krox/store`, a log that the Linux line takes over
into the home folder (`store.c`, `save.h`, `src/tools/store.c`). Everything else is only read: virtio disks and SATA CD drives. Files come page by page when they are
needed; pages nobody uses are dropped when memory is short, and read again later. The desktop uses about 40 MB (50 on a machine with 4 GB).

| File | What is in it |
|---|---|
| boot.S, main.c | start, interrupts, clock |
| mm.c | memory, copy on write, what happens when memory is full |
| sched.c, sig.c, exec.c | programs, threads, signals, starting files |
| fs.c, mkimg.py | files, and the packer of the system image |
| dev.c | screen, terminals, keyboard, mouse |
| ipc.c | pipes, sockets, epoll, futex, timers |
| disk.c, store.c, save.h | reading disks, and the log that keeps your files |
| sound.c | sound (Intel HDA), and mixing several programs |
| box.c, ghost.c | limits and rights of an app, and apps that leave no trace |
| net.c | network cards (virtio, Intel e1000/e1000e), ARP, IP, UDP, TCP, DHCP |
| usb.c | USB 3 controllers (xHCI): keyboards, mice, tablets, hubs, plugging in and out |
| procfs.c, sys.c | /proc, and the table of calls |

Missing: Wi-Fi, IPv6, microphone, USB sticks and other USB devices than keyboards, mice and hubs, USB controllers older than xHCI, graphics cards, more than one processor, native 32-bit Linux programs, disks other than the two kinds above.

Build: `make kernel`, then `image/42-kernel-image.sh` packs the system for it.

Brave runs without its sandbox here, because the kernel has no namespaces or seccomp yet. Do not use it for accounts that matter.

Test options for the start line: `serial`, `text`, `netdrop=N` (loses one packet in N), `errs=1` (shows failing calls), `trace=NAME`.
