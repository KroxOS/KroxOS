# KroxOS

Kendi masaüstü ve sıfırdan yazılmış kendi çekirdeği (**Krox**) olan, Windows .exe programlarını açan bir işletim sistemi. Sürüm 1.2.

Açılış menüsünde iki yol var, ikisi de aynı masaüstünü ve aynı dosyaları gösterir:

| | Günlük KroxOS | Krox çekirdeği |
|---|---|---|
| Çekirdek | Linux (Ubuntu 24.04 tabanı) | Bizim yazdığımız, içinde Linux kodu yok |
| .exe | 32 ve 64-bit, Wine ile | 32 ve 64-bit, Wine ile |
| Gerçek bilgisayar sürücüleri | Linux'takiler | Çok az: Wi-Fi, USB ve ekran kartı sürücüsü yok |
| İşlemci çekirdeği | Hepsi | Bir |

Pencere yöneticisi, çubuk, animasyonlar, Dosyalar, Terminal, Ayarlar, Editör, Görevler ve uygulama kalkanı bu depodaki C kodudur. Linux, Wine, Brave, DXVK, VKD3D ve Ubuntu paketleri bizim değildir, kendi lisanslarıyla gelir.

## Güncelleme
Hazır paketler `update` dalındadır. Kurulu KroxOS'ta **Ayarlar > Güncelleme** yeter. 0.4 kullanıyorsan bir kere, KroxOS'un içindeki Terminal'de:

    curl -fsSL https://raw.githubusercontent.com/mostarbosna555-a11y/KroxOS/update/kur.sh | bash

Her paket imzalıdır; imzası tutmayan hiçbir şey kurulmaz.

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
Kurulum sadece seri numarası `KROXDISK` olan boş sanal diski kabul eder. CD ya da USB'den açılınca kaydettiklerin kapatınca silinir.

## Lisans
© 2026-2027 BOLSNAK. [GPL-3.0](LICENSE): kullan, değiştir, dağıt. Dağıtırsan kodunu aç ve "KroxOS'tan alınmıştır" yazısını bağlantısıyla koru; ek koşullar [NOTICE.md](NOTICE.md) dosyasında.

## Yazı tipleri
Barlow Semi Condensed ve JetBrains Mono, SIL Open Font License 1.1 (`assets/fonts`).
