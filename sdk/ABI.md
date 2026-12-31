# KroxOS yerli ABI, sürüm 1

* x86-64, küçük uçlu. Program: ELF64, `ET_EXEC` ya da kendi kendini yerleştiren `ET_DYN`, **PT_INTERP yok**, hem yazılıp hem
  çalıştırılan parça yok. `PT_NOTE` içinde sahibi `KroxOS`, türü 1, verisi 4 baytlık ABI sürümü olan bir not bulunur.
* Başlangıç: `rsp` -> argc, argv..., 0, envp..., 0, auxv (System V). Diğer yazmaçların değeri belirsizdir.
* Çağrı: `syscall`; numara `rax`, parametreler `rdi rsi rdx r10 r8 r9`, sonuç `rax` (-1..-4095 hata). `rcx` ve `r11` bozulur.
* Numaralar ve yapılar Linux x86-64 ile aynıdır; aşağıdakiler sürüm 1'in sözüdür, iki çekirdek de bunları tutar.

| no | çağrı | not |
|---|---|---|
| 0 1 2 3 | read write open close | |
| 7 | poll | |
| 9 11 | mmap munmap | özel, adsız bellek |
| 29 30 31 | shmget shmat shmctl | ekranla ortak resim |
| 35 | nanosleep | |
| 39 | getpid | |
| 41 42 | socket connect | AF_UNIX hep, AF_INET `net` izniyle |
| 44 45 | sendto recvfrom | |
| 63 | uname | `Krox` ya da `Linux` |
| 74 82 83 87 | fsync rename mkdir unlink | |
| 228 | clock_gettime | 0 ve 1 numaralı saat |
| 231 | exit_group | |
| 318 | getrandom | |

## Ortam

`KROX_APP` uygulamanın kimliği, `KROX_DATA` yazabileceği klasör (çalışma klasörü de odur), `DISPLAY` ekran.

## Sınırlar

Bir uygulama kendi sınırını göremez ve değiştiremez; `krox-box PID ...` ile dışarıdan konur. Kendi çekirdeğimizde bunun yüzü
`/proc/PID/krox` dosyasıdır; her satır `ad değer`:

    frozen 0|1            cpu_quota_percent 0..100     max_memory_bytes N
    network_allowed 0|1   ghost 1 (başlamadan önce)    app AD     rule 0|1 /yol/başı     rules 0     join PID

Reddedilen her şey `/dev/krox-radar`dan okunur: `pid <sekme> ad <sekme> files|net|call <sekme> hedef`.

Bellek sınırı aşılırsa çekirdek o uygulamayı kapatır; başkasını değil. Reddedilen dosya -13 (EACCES), reddedilen ağ -101 (ENETUNREACH)
ya da -1 (EPERM) döner.
