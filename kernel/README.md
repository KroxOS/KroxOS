# The Krox kernel
Written from scratch, no Linux code. x86_64, one processor, started by GRUB (multiboot2) with BIOS or UEFI.
It has its own TCP/IP and runs the Brave browser. It answers the same calls as Linux, so ready-made programs run on it unchanged: the X server, our desktop, and Wine for 64-bit Windows programs.

It cannot write to a disk: `disk.c` holds read commands only (virtio disks and SATA CD drives). Files come from the disc page by page when they are
needed; pages nobody uses are dropped when memory is short, and read again later. The desktop uses about 40 MB (50 on a machine with 4 GB).

| File | What is in it |
|---|---|
| boot.S, main.c | start, interrupts, clock |
| mm.c | memory, copy on write, what happens when memory is full |
| sched.c, sig.c, exec.c | programs, threads, signals, starting files |
| fs.c, mkimg.py | files, and the packer of the system image |
| dev.c | screen, terminals, keyboard, mouse |
| ipc.c | pipes, sockets, epoll, futex, timers |
| net.c | network cards (virtio, Intel e1000/e1000e), ARP, IP, UDP, TCP, DHCP |
| procfs.c, sys.c | /proc, and the table of calls |

Missing: Wi-Fi, IPv6, sound, USB devices, graphics cards, more than one processor, 32-bit programs, writing to disks.

Build: `make kernel`, then `image/42-kernel-image.sh` packs the system for it.

Brave runs without its sandbox here, because the kernel has no namespaces or seccomp yet. Do not use it for accounts that matter.

Test options for the start line: `serial`, `text`, `netdrop=N` (loses one packet in N), `errs=1` (shows failing calls), `trace=NAME`.
