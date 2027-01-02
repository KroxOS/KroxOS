# KroxOS

Kendi masaüstü ve sıfırdan yazılmış kendi çekirdeği (**Krox**) olan, Windows .exe programlarını açan bir işletim sistemi. Sürüm 1.4.

İndir: [Releases](https://github.com/KroxOS/KroxOS/releases/latest) | Gelişmeler: [instagram.com/kroxos.tr](https://www.instagram.com/kroxos.tr)

Açılış menüsünde iki yol var, ikisi de aynı masaüstünü ve aynı dosyaları gösterir:

| | Günlük KroxOS | Krox çekirdeği |
|---|---|---|
| Çekirdek | Linux (Ubuntu 24.04 tabanı) | Bizim yazdığımız, içinde Linux kodu yok |
| .exe | 32 ve 64-bit, Wine ile | 32 ve 64-bit, Wine ile |
| Gerçek bilgisayar sürücüleri | Linux'takiler | Az: USB klavye, fare, bellek ve USB'den internet var; Wi-Fi ve ekran kartı sürücüsü yok |
| İşlemci çekirdeği | Hepsi | 16'ya kadar |

Pencere yöneticisi, çubuk, animasyonlar, Dosyalar, Terminal, Ayarlar, Editör, Görevler ve uygulama kalkanı bu depodaki C kodudur. Linux, Wine, Brave, DXVK, VKD3D ve Ubuntu paketleri bizim değildir, kendi lisanslarıyla gelir.

## Güncelleme
Hazır paketler `update` dalındadır. Kurulu KroxOS'ta **Ayarlar > Güncelleme** yeter. 0.4 kullanıyorsan bir kere, KroxOS'un içindeki Terminal'de:

    curl -fsSL https://raw.githubusercontent.com/KroxOS/KroxOS/update/kur.sh | bash

KroxOS'u USB bellekten (1.2 ya da sonrası) kullanıyorsan, yine Terminal'de:

    curl -fsSL https://raw.githubusercontent.com/KroxOS/KroxOS/update/usb.sh | bash

Belleği yeni sürüme geçirir ve dosyaların için yer açar; sadece açıldığı USB'ye yazar.

Her paket imzalıdır; imzası tutmayan hiçbir şey kurulmaz.

## Güvenlik durumu
Krox çekirdeği genç bir çekirdektir; önemli hesaplarını ve işini ona emanet etme. Günlük KroxOS'ta Linux çekirdeği çalışır.

1.4'ten sonra, bu depodaki kodda olanlar (yayınlanan 1.4 paketinde **yok**, 1.5 ile gelecek):
- Rastgele sayılar ChaCha20 ile üretilir. 1.4'te tahmin edilebiliyordu.
- Çekirdeğin kodu yazılamaz, verisi çalıştırılamaz; SMEP, SMAP ve UMIP işlemcide varsa açılır, yığın koruması vardır, programın yığını her açılışta başka yerdedir.
- Kodu baştan okuyup normal bir kullanıcının yapabildiği, yapmaması gereken işler bulundu ve kapatıldı. Her biri `tests/hole_test.c` ile yeniden denenir.
- `tests/fuzz.c` çekirdeğe milyonlarca bozuk çağrı yollar.

Eksikler: Meltdown için sayfa tablosu ayrımı (eski Intel işlemciler), çekirdeğin kendi adresinin rastgele olması, seccomp ve ad alanları (Brave bu yüzden Krox'ta kum havuzu olmadan çalışır), dışarıdan birinin incelemesi. Açık bulursan GitHub'da Issue aç.

## Antivirüs
**Ayarlar > Antivirüs**, ClamAV motorunu kullanır: inen dosyalara ve açılan .exe'lere bakar, bulduğunu karantinaya alır. Virüs listesini ilk seferde indirmen gerekir. Hiçbir antivirüs her şeyi yakalamaz.

## Klasörler
| Klasör | İçinde |
|---|---|
| `kernel/` | Krox çekirdeği ([ayrıntı](kernel/README.md)) |
| `src/` | masaüstü, uygulamalar, .exe açıcı, kalkan, dosya deposu |
| `sdk/` | KroxOS için uygulama yazma ([ayrıntı](sdk/README.md)) |
| `image/` | disk kalıbını kuran betikler ve sisteme konan dosyalar |
| `update/` | güncelleme paketini yapan betik |
| `tests/` | denemeler |
| `docs/` | ilk tasarım (0.1) |

## Derleme (Ubuntu 24.04)
    make            # masaüstü ve uygulamalar, build/ içine
    make kernel     # Krox çekirdeği
    make check      # denemeler

Disk kalıbı, root olarak ve tercihen sanal makinede:

    debootstrap --variant=minbase --components=main,restricted,universe,multiverse noble root http://archive.ubuntu.com/ubuntu
    image/10-packages.sh root && image/20-configure.sh root downloads && image/30-iso.sh root downloads kroxos.iso

`downloads/` içinde npp.zip (Notepad++ 8.7.5), dxvk.tar.gz (2.5.3), vkd3d.tar.zst (2.14.1), mono.tar.xz (wine-mono 8.1.0) ve `sb/` (açılmış shim-signed ve grub-efi-amd64-signed) bulunur.

## Gerçek diske dokunma
Kurulum sadece seri numarası `KROXDISK` olan boş sanal diski kabul eder. CD'den açılınca kaydettiklerin kapatınca silinir; USB'de **Ayarlar > Depolama > Yaptıklarımı bu USB'de sakla** dersen kalır.

## Lisans
© 2026-2027 BOLSNAK. [GPL-3.0](LICENSE): kullan, değiştir, dağıt. Dağıtırsan kodunu aç ve "KroxOS'tan alınmıştır" yazısını bağlantısıyla koru; ek koşullar [NOTICE.md](NOTICE.md) dosyasında.

## Yazı tipleri
Barlow Semi Condensed ve JetBrains Mono, SIL Open Font License 1.1 (`assets/fonts`).
