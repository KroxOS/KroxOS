# KroxOS SDK

Yerli bir KroxOS uygulaması **tek dosyalık, statik bir ELF** programıdır. C kütüphanesi, GTK, hiçbir bağımlılık yoktur;
`krox.h` tek başına yeter. Aynı dosya iki çekirdekte de (Linux satırı ve kendi Krox çekirdeğimiz) çalışır.

## Bir uygulama = bir klasör

    selam/
      app.txt     id=selam  name=Selam  version=1.0  about=...  caps=net,files:Documents
      app.c       kaynak (paketlenmez)
      icon.svg

    #include "krox.h"
    int main(void) {
        kx_open("Selam", 480, 320);
        for (KxEvent e; kx_running(); kx_show()) {
            while (kx_event(&e)) if (e.type == KX_KEY && e.key == KX_ESC) kx_close();
            kx_clear(kx_theme.base);
            kx_text(40, 140, 32, kx_theme.text, "Selam!");
        }
    }

Derle, paketle, kur, sil:

    ./build.sh selam                    # selam/app ve selam-1.0.krx
    krox-app install selam-1.0.krx      # ~/Apps/selam ; istediği izinleri tek tek sorar
    krox-app run selam                  # ya da komut paletine "selam" yaz
    krox-app remove selam               # klasör gider, izinleri gider, geriye hiçbir şey kalmaz

Bir uygulama her şeyini kendi klasöründe tutar (`kx_save`, `kx_load` -> `KROX_DATA`). Menüye girmek için de başka yere bir şey
yazılmaz: kabuk `~/Apps/*/app.txt` dosyalarını okur.

## İzinler

`caps=` sadece istektir; veren sensin. Verilmeyen şeye uzanınca çağrı hata döner ve İzin Radarı'nda görünür.

| istek | anlamı |
|---|---|
| `net` | bu makineden dışarı bağlanmak (127.0.0.1 hep serbest) |
| `files:Documents` | ev klasöründeki o klasör |
| `clip` | pencere önde değilken de panoyu okumak |

Kendi klasörü, `~/Downloads`, `/tmp` ve gizli ayar klasörleri (`~/.config/...`) hep serbesttir; `~/.ssh`, `~/.config/krox` ve tarayıcı
profili hiçbir uygulamaya açılmaz.

## krox.h'de ne var

* pencere: `kx_open kx_running kx_event kx_show kx_wait kx_close`, `kx_px kx_w kx_h` (resim, 0xRRGGBB)
* çizim: `kx_clear kx_box kx_disc kx_light kx_dot kx_text kx_text_mid kx_text_width kx_mix`, renkler `kx_theme`
* zaman, rastgele: `kx_time kx_sleep kx_rand kx_random`
* dosya: `kx_load kx_save`
* yazı: `kx_print kx_log kx_number`
* bellek: `kx_alloc kx_free`, sayı: `kx_sqrt kx_sin kx_cos kx_clamp`
* gerisi: `kx_sys(numara, ...)`, bkz. ABI.md

`kx_show()` saniyede 60 kareye kendisi oturur. Duran bir program `kx_wait(ms)` kullanırsa hiç işlemci harcamaz (`hesap` örneği).
Örnekler: `sekme/` (oyun), `hesap/` (hesap makinesi).
