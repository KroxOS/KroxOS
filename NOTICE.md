# KroxOS © 2026-2027 BOLSNAK

https://github.com/KroxOS/KroxOS

## Türkçe (kısaca)
KroxOS özgür yazılımdır: GNU Genel Kamu Lisansı sürüm 3 (GPL-3.0) koşullarıyla kullanabilir, değiştirebilir ve dağıtabilirsin. Tam metin [LICENSE](LICENSE) dosyasında. Hiçbir garanti verilmez.

Lisansın 7. maddesine dayanan ek koşullar. Bu kodu ya da değiştirilmiş halini dağıtan herkes:

1. Şu yazıyı ve bağlantıyı belgelerinde, ve programın bir "Hakkında" ekranı varsa orada da korur:
   **"KroxOS'tan alınmıştır (BOLSNAK) - https://github.com/KroxOS/KroxOS"** (madde 7b)
2. Kodun aslını kendisi yazmış gibi göstermez; değiştirdiyse özgün KroxOS olmadığını belirtir. (madde 7c)

İki dil arasında fark olursa aşağıdaki İngilizce metin geçerlidir.

## English
KroxOS is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License, version 3, as published by the Free Software Foundation. It is distributed WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See [LICENSE](LICENSE).

Additional terms under section 7 of that license. Anyone who conveys this code, or a work based on it:

1. must preserve this attribution and link in its documentation, and in the Appropriate Legal Notices that the work displays, if it displays any:
   **"Based on KroxOS by BOLSNAK - https://github.com/KroxOS/KroxOS"** (section 7b)
2. must not misrepresent the origin of the code, and must mark modified versions as different from the original KroxOS. (section 7c)

## Not covered
These keep their own licenses: the fonts in `assets/fonts` and the two headers made from them, `kernel/font.h` and `sdk/kxfont.h` (SIL Open Font License 1.1); and everything that is downloaded while the system is built (Linux, Wine, Brave, DXVK, VKD3D, Notepad++, Ubuntu packages).
- ClamAV and libmspack, which the update packages carry unchanged as Ubuntu built them (GPL-2.0 and LGPL-2.1); their source: https://packages.ubuntu.com/source/noble-updates/clamav and https://packages.ubuntu.com/source/noble-updates/libmspack

## Wi-Fi

`wifi/rtw89/` is Realtek's driver for its own cards, Copyright(c) 2019-2024 Realtek Corporation, offered under GPL-2.0 or BSD-3-Clause; the SPDX line at the top of each file stays. The card's firmware (`rtw89/*.bin`) belongs to Realtek and comes unchanged from the linux-firmware collection under its own licence. Everything else in `wifi/` is ours.
