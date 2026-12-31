/* The words of the desktop in Turkish. T("English") gives the Turkish text when that is the chosen language.
   What is not in the table is shown as it is. */
#ifndef KROX_TR_H
#define KROX_TR_H
#include "theme_data.h"
static const char *const krox_words[][2] = {
    /* bar */
    { "Every app is here. Click, or press the Windows key", "Bütün uygulamalar burada. Tıkla ya da Windows tuşuna bas" },
    { "Battery", "Pil" }, { "Online", "İnternet var" }, { "Offline", "İnternet yok" }, { "Muted", "Sessiz" }, { "Sound", "Ses" }, { "Untitled", "Adsız" },
    { "Type to find an app", "Uygulama aramak için yaz" }, { "No app with that name", "Bu isimde uygulama yok" },
    { "Click again to shut down", "Kapatmak için tekrar tıkla" }, { "Shut down", "Kapat" }, { "Click again to restart", "Yeniden başlatmak için tekrar tıkla" }, { "Restart", "Yeniden başlat" },
    { "Files", "Dosyalar" }, { "Terminal", "Terminal" }, { "Settings", "Ayarlar" }, { "Task manager", "Görevler" }, { "Windows settings", "Windows ayarları" }, { "Windows program", "Windows programı" }, { "Install KroxOS", "KroxOS'u kur" },
    { "Browse the internet", "İnternette gez" }, { "Look, screen, sound, network", "Görünüm, ekran, ses, internet" }, { "Folders, USB sticks, programs", "Klasörler, USB bellekler, programlar" }, { "Type commands", "Komut yaz" },
    { "How .exe programs run", ".exe programlarının çalışma ayarları" }, { "What is running, and how to stop it", "Ne çalışıyor, nasıl durdurulur" }, { "Text editor, a Windows program", "Metin düzenleyici, bir Windows programı" }, { "Put it on a disk and keep your files", "Diske kur, dosyaların kalsın" },
    { "Frozen. Close again to kill it", "Dondu. Zorla kapatmak için tekrar kapat" },
    /* files */
    { "OK", "Tamam" }, { "Cancel", "Vazgeç" }, { "Unknown error", "Bilinmeyen hata" }, { "That did not open", "Açılmadı" }, { "This folder cannot be opened", "Bu klasör açılamıyor" },
    { "%d items%s", "%d öğe%s" }, { "%d item%s", "%d öğe%s" }, { ", read-only", ", salt okunur" }, { "This folder is empty", "Bu klasör boş" }, { "There is no such folder", "Böyle bir klasör yok" }, { "This folder belongs to the system", "Bu klasör sisteme ait" }, { "Your user is not allowed to look inside.", "İçine bakma iznin yok." },
    { "Home", "Ev" }, { "This picture cannot be shown", "Bu resim gösterilemiyor" }, { "The .zip could not be extracted", ".zip çıkarılamadı" }, { "It is locked with a password.", "Şifreyle kilitli." }, { "It is damaged, incomplete, or there is no room left.", "Bozuk, yarım inmiş ya da yer kalmamış." },
    { "Nothing can be written here", "Buraya yazılamıyor" }, { "Copy the .zip to your Home folder first.", "Önce .zip dosyasını Ev klasörüne kopyala." }, { "Extracting...", "Çıkarılıyor..." }, { "This file cannot be read", "Bu dosya okunamıyor" }, { "It belongs to the system, or it was removed.", "Sisteme ait ya da silinmiş." },
    { "Nothing installed opens this kind of file", "Bu tür dosyayı açan bir program yok" }, { "If you have a Windows program for it, open the program and choose the file from there.", "Bunun için bir Windows programın varsa onu aç, dosyayı oradan seç." },
    { "That name does not work", "Bu isim olmaz" }, { "A name needs at least one letter and cannot contain /", "İsimde en az bir harf olmalı, / olmamalı" }, { "Rename", "Adını değiştir" }, { "That name is taken", "Bu isim dolu" }, { "Another file here already has it.", "Burada aynı isimde başka bir dosya var." }, { "The name was not changed", "İsim değişmedi" }, { "This place is read-only.", "Burası salt okunur." },
    { "New folder", "Yeni klasör" }, { "Create", "Oluştur" }, { "The folder was not created", "Klasör oluşturulamadı" }, { "Trash", "Çöp" }, { "Already in the Trash", "Zaten çöpte" }, { "To delete everything in it for good, use Empty Trash in the right-click menu.", "İçindekileri tamamen silmek için sağ tık menüsünden Çöpü boşalt." },
    { "Not everything went to the Trash", "Hepsi çöpe gitmedi" }, { "This place is read-only, or it has no Trash. Nothing was deleted.", "Burası salt okunur ya da çöpü yok. Hiçbir şey silinmedi." }, { "The Trash is not empty yet", "Çöp tam boşalmadı" }, { "Empty the Trash?", "Çöp boşaltılsın mı?" }, { "Everything in it is deleted for good.", "İçindeki her şey geri gelmeyecek şekilde silinir." }, { "Empty Trash", "Çöpü boşalt" }, { "Keep", "Kalsın" },
    { "Not everything was copied", "Hepsi kopyalanmadı" }, { "There is no room left here.", "Burada yer kalmadı." }, { "A folder cannot go into itself", "Klasör kendi içine giremez" }, { "Moving...", "Taşınıyor..." }, { "Copying...", "Kopyalanıyor..." },
    { "Opens read-only, so nothing on it can be changed", "Salt okunur açılır, içinde hiçbir şey değişmez" }, { "USB disk", "USB disk" }, { "Disks", "Diskler" }, { "This disk cannot be opened", "Bu disk açılamıyor" }, { "It may be encrypted, not shut down properly (start its own system once and shut it down), or in a format KroxOS cannot read. Nothing on it was changed.", "Şifreli olabilir, düzgün kapatılmamış olabilir (kendi sistemini bir kere açıp kapat) ya da KroxOS bu biçimi okuyamıyordur. İçinde hiçbir şey değişmedi." },
    { "You can take it out", "Çıkarabilirsin" }, { "Everything is written.", "Her şey yazıldı." }, { "It is still in use", "Hâlâ kullanılıyor" }, { "Close the programs that use it and try again.", "Onu kullanan programları kapatıp tekrar dene." }, { "Safely remove", "Güvenle çıkar" }, { "This is not a picture", "Bu bir resim değil" }, { "Pick a .jpg or .png file.", ".jpg ya da .png seç." },
    { "Open", "Aç" }, { "Set as wallpaper", "Duvar kâğıdı yap" }, { "Cut", "Kes" }, { "Copy", "Kopyala" }, { "Move to Trash", "Çöpe taşı" }, { "Paste", "Yapıştır" }, { "Open terminal here", "Burada terminal aç" }, { "Hide hidden files", "Gizli dosyaları gizle" }, { "Show hidden files", "Gizli dosyaları göster" }, { "Back", "Geri" }, { "Forward", "İleri" }, { "Up", "Yukarı" },
    { "Name", "İsim" }, { "Size", "Boyut" }, { "Changed", "Değişme" }, { "Desktop", "Masaüstü" }, { "Downloads", "İndirilenler" }, { "Documents", "Belgeler" }, { "Pictures", "Resimler" }, { "Apps", "Programlar" },
    /* task manager */
    { "Screen", "Ekran" }, { "Windows support (closes by itself)", "Windows desteği (kendi kapanır)" }, { "This one belongs to the system", "Bu sisteme ait" }, { "Ending it could stop the screen, the sound or the internet.", "Kapatırsan ekran, ses ya da internet gidebilir." }, { "End %s?", "%s kapatılsın mı?" }, { "What is not saved in it is lost.", "Kaydetmediklerin kaybolur." }, { "End it", "Kapat" }, { "Show the system too", "Sistemi de göster" }, { "Processor", "İşlemci" }, { "App", "Uygulama" }, { "End", "Kapat" },
    { "Stopped", "Donduruldu" }, { "Stop", "Dondur" }, { "Go on", "Çöz" }, { "Limit...", "Sınırla..." }, { "Limits", "Sınır" }, { "offline", "internetsiz" }, { "Limit %s", "%s için sınır" }, { "Memory, at most", "RAM en çok" }, { "Processor, at most", "İşlemci en çok" }, { "May use the internet", "İnternete çıkabilir" }, { "Apply", "Uygula" }, { "It keeps its memory and uses no processor until it goes on", "RAM'deki yeri kalır, çözülene kadar hiç işlemci kullanmaz" }, { "That did not work", "Olmadı" }, { "Without it nothing could be clicked, so it is not held back.", "O durursa hiçbir yere tıklayamazsın, o yüzden sınırlanmaz." },
    { "this app is not yours, or you are in a box yourself", "Bu uygulama senin değil ya da sen de sınırlı bir uygulamanın içindesin" }, { "one part of the app is not yours", "Uygulamanın bir parçası senin değil" }, { "it already uses more memory than that", "Şu an zaten bundan fazla RAM kullanıyor. Daha yüksek bir sınır koy." }, { "that memory limit is too small", "Bu RAM sınırı çok küçük" }, { "it cannot freeze itself", "Kendini donduramaz" }, { "the kernel refused", "Çekirdek kabul etmedi" }, { "that process is gone", "O program artık çalışmıyor" }, { "this session has no app groups", "Bu oturumda uygulama grupları kurulu değil" }, { "the network filter did not load", "Ağ filtresi yüklenemedi" }, { "no memory for the table", "Tablo için RAM yok" }, { "no group could be made", "Grup oluşturulamadı" }, { "the kernel did not get all of it to stop", "Çekirdek hepsini durduramadı" }, { "this belongs to the screen; without it nothing could be clicked", "Bu ekrana ait; o durursa hiçbir yere tıklayamazsın" },
    { "Freezing", "Dondurma" }, { "counts while frozen", "donukken sayıyor mu" }, { "%ld in one second before, %ld in two seconds frozen", "önce 1 saniyede %ld, donukken 2 saniyede %ld" }, { "processor time while frozen", "donukken işlemci süresi" }, { "goes on after thawing", "çözülünce devam ediyor" }, { "can be ended while frozen", "donukken kapatılabiliyor" }, { "Processor share", "İşlemci payı" }, { "limit %d%%, two processes", "sınır %%%d, iki süreç" }, { "took %.1f%%", "aldığı %%%.1f" }, { "Memory", "RAM" }, { "limit 64 MB", "sınır 64 MB" }, { "got %ld MB, then the kernel ended it", "%ld MB aldı, sonra çekirdek kapattı" }, { "got %ld MB, then the kernel said: %s", "%ld MB aldı, sonra çekirdek dedi ki: %s" }, { "the same without a limit", "aynısı sınırsız" }, { "got %ld MB", "%ld MB aldı" }, { "Network", "Ağ" }, { "no internet here, so only the refusal can be shown", "burada internet yok, yalnız reddettiği görülebilir" }, { "before: the name server", "önce: DNS sunucusu" }, { "answered", "cevap verdi" }, { "with the network off", "ağ kapalıyken" }, { "inside this machine", "makinenin içi (127.0.0.1)" }, { "still works", "çalışıyor" }, { "does not work", "çalışmıyor" }, { "other apps", "diğer uygulamalar" }, { "still online", "hâlâ bağlı" }, { "%d of the checks failed.\n", "%d kontrol tutmadı.\n" }, { "All of it holds.\n", "Hepsi tutuyor.\n" },
    /* terminal */
    { "\r\n\033[90mFinished%s. Press Enter to close.\033[0m\r\n", "\r\n\033[90mBitti%s. Kapatmak için Enter'a bas.\033[0m\r\n" }, { " with an error", ", ama hata verdi" },
    /* .exe */
    { "Opening %s", "%s açılıyor" }, { "%s cannot be opened", "%s açılamıyor" }, { "%s did not start", "%s başlamadı" }, { "The terminal did not start", "Terminal başlamadı" },
    { "It is a 32-bit program. The Krox kernel runs 64-bit programs so far. Start KroxOS with the other line of the start menu and it opens there.", "Bu 32-bit bir program. Krox çekirdeği şimdilik 64-bit programları çalıştırıyor. KroxOS'u açılış menüsündeki diğer satırla başlatırsan orada açılır." },
    { "It is made for ARM computers. Look for the x64 or 64-bit version on the maker's site.", "ARM bilgisayarlar için yapılmış. Yapanın sitesinde x64 ya da 64-bit sürümünü ara." },
    { "It is a program for MS-DOS or very old Windows (16-bit). KroxOS runs 32-bit and 64-bit Windows programs.", "MS-DOS ya da çok eski Windows (16-bit) programı. KroxOS 32-bit ve 64-bit Windows programlarını çalıştırır." },
    { "This is a part of another program, not a program itself. Look for a different .exe in the same folder.", "Bu başka bir programın parçası, kendisi program değil. Aynı klasörde başka bir .exe ara." },
    { "This is a Windows driver. KroxOS has its own drivers, so you do not need it.", "Bu bir Windows sürücüsü. KroxOS'un kendi sürücüleri var, buna gerek yok." },
    { "This starts before an operating system does, so no operating system can open it.", "Bu, işletim sisteminden önce çalışır; hiçbir işletim sistemi onu açamaz." },
    { "The file is damaged or was not downloaded completely. Download it again.", "Dosya bozuk ya da yarım inmiş. Tekrar indir." }, { "It has the name of a Windows program, but there is something else inside.", "Adı Windows programı gibi ama içinde başka bir şey var." }, { "The file cannot be read. It may have been moved, or the USB stick was pulled out.", "Dosya okunamıyor. Taşınmış ya da USB bellek çıkarılmış olabilir." },
    { "The computer or the stick was too slow this time. Try once more.", "Bilgisayar bu sefer yavaş kaldı. Bir daha dene." }, { "The part of the system that runs Windows programs is missing.", "Windows programlarını çalıştıran sistem parçası eksik." },
    { "It needs %.*s, which is not on this system. If the program came as a .zip, extract all of it first. Otherwise install what the maker lists under requirements, often \"Visual C++ Redistributable\".", "%.*s lazım ama sistemde yok. Program .zip olarak geldiyse önce hepsini çıkar. Değilse yapanın gereksinimler kısmında yazanı kur, çoğu zaman \"Visual C++ Redistributable\" olur." },
    { "It uses an anti-cheat that only accepts real Windows. That cannot be fixed from here.", "Sadece gerçek Windows'u kabul eden bir hile koruması kullanıyor. Bu buradan düzeltilemez." }, { "It closed right after starting, with error %d. Not every Windows program works here yet; an older or 32-bit version sometimes does.", "Açılır açılmaz kapandı, hata %d. Her Windows programı henüz çalışmıyor; eski ya da 32-bit sürümü bazen çalışır." },
    /* settings */
    { "Look", "Görünüm" }, { "Internet", "İnternet" }, { "Keyboard", "Klavye" }, { "About", "Hakkında" }, { "Colours", "Renkler" }, { "Wallpaper", "Duvar kâğıdı" }, { "Krox lines", "Krox çizgileri" }, { "Plain", "Düz" }, { "Your picture...", "Kendi resmin..." }, { "Moving windows", "Hareketli pencereler" }, { "Pick a picture", "Bir resim seç" }, { "Use it", "Bunu kullan" }, { "Language", "Dil" },
    { "The screen refused that size", "Ekran bu boyutu kabul etmedi" }, { "Nothing was changed.", "Hiçbir şey değişmedi." }, { "Keep this size?", "Bu boyut kalsın mı?" }, { "Go back", "Geri dön" }, { "Going back in 12 seconds.", "12 saniye içinde eskisine dönülecek." }, { "Going back in %d seconds.", "%d saniye içinde eskisine dönülecek." },
    { "You can also scroll on the sound part of the bar.", "Çubuktaki ses kısmında tekerleği çevirerek de ayarlayabilirsin." }, { "No speakers or headphones were found.", "Hoparlör ya da kulaklık bulunamadı." }, { "Volume", "Ses düzeyi" }, { "Mute", "Sessiz" },
    { "Connected to %s", "%s ağına bağlandın" }, { "Not connected", "Bağlı değil" }, { "Could not connect", "Bağlanamadı" }, { "The password is wrong. Check capital letters and the TR/US layout on the bar.", "Şifre yanlış. Büyük harflere ve çubuktaki TR/US düzenine bak." }, { "The network did not answer. Move closer or try again.", "Ağ cevap vermedi. Yaklaş ya da tekrar dene." }, { "Wi-Fi password", "Wi-Fi şifresi" }, { "Show password", "Şifreyi göster" }, { "Connect", "Bağlan" }, { "Connected", "Bağlı" }, { "Connecting to %s...", "%s ağına bağlanılıyor..." },
    { "strong", "güçlü" }, { "fine", "iyi" }, { "weak", "zayıf" }, { "open", "açık" }, { "password", "şifreli" }, { "No Wi-Fi networks found. A network cable works without any setup.", "Wi-Fi ağı bulunamadı. Kablo ayarsız çalışır." }, { "Looking for networks...", "Ağlar aranıyor..." }, { "Look again", "Tekrar ara" },
    { "You are online through a cable.", "Kabloyla internettesin." }, { "You are online through %s.", "%s ile internettesin." }, { "You are not online.", "İnternette değilsin." }, { "This computer has no Wi-Fi card that KroxOS can use. In a virtual machine that is normal: it shares the internet of the computer it runs on, and sees it as a cable.", "KroxOS'un kullanabileceği bir Wi-Fi kartı yok. Sanal makinede bu normal: çalıştığı bilgisayarın internetini paylaşır ve onu kablo gibi görür." },
    { "Layouts", "Düzenler" }, { "Turkish Q, then US", "Türkçe Q, sonra US" }, { "Turkish F, then US", "Türkçe F, sonra US" }, { "US, then Turkish Q", "US, sonra Türkçe Q" }, { "Switch between the two with Super + Space, or click TR on the bar.", "İkisi arasında Super + Boşluk ile ya da çubukta TR'ye tıklayarak geç." },
    { "Maximize", "Büyüt" }, { "Half the screen", "Ekranın yarısı" }, { "Show the desktop", "Masaüstünü göster" }, { "Kill a frozen program", "Donan programı kapat" }, { "Next window", "Sonraki pencere" }, { "Kernel", "Çekirdek" }, { "Built on", "Temeli" }, { "Ubuntu 24.04 packages, Wine", "Ubuntu 24.04 paketleri, Wine" }, { "Krox, our own", "Krox, bizim yaptığımız" }, { "%ld MB of %ld MB in use", "%2$ld MB'ın %1$ld MB'ı kullanımda" }, { "%.0f MB of %.0f MB", "%2$.0f MB'ın %1$.0f MB'ı" },
    { "KroxOS is running from its disc. What you save is gone after a restart. Install it from the apps menu to keep your files.", "KroxOS diskinden çalışıyor. Kaydettiklerin yeniden başlatınca gider. Dosyaların kalsın istiyorsan uygulamalar menüsünden kur." }, { "KroxOS is installed. Your files stay after a restart.", "KroxOS kurulu. Dosyaların yeniden başlatınca kalır." },
    /* updates */
    { "Updates", "Güncelleme" }, { "KroxOS %s is out", "KroxOS %s çıktı" }, { "The update is installed", "Güncelleme kuruldu" }, { "It starts working after a restart.", "Yeniden başlatınca devreye girer." }, { "KroxOS is up to date", "KroxOS güncel" }, { "KroxOS is not installed yet", "KroxOS henüz kurulu değil" }, { "Updates need a place to stay. Install KroxOS from the apps menu first.", "Güncellemelerin duracağı bir yer lazım. Önce uygulamalar menüsünden KroxOS'u kur." },
    { "Updates come through the other line", "Güncelleme diğer satırdan yapılıyor" }, { "The Krox kernel cannot save yet. Start KroxOS with the first line of the menu and update there; this kernel is updated along with it.", "Krox çekirdeği henüz diske yazamıyor. KroxOS'u menünün ilk satırıyla aç ve orada güncelle; bu çekirdek de onunla birlikte güncellenir." },
    { "The update page did not answer", "Güncelleme sayfası cevap vermedi" }, { "Check the internet and try again.", "İnternete bakıp tekrar dene." }, { "Check the internet and try again. Nothing was changed.", "İnternete bakıp tekrar dene. Hiçbir şey değişmedi." }, { "The update was not taken", "Güncelleme kabul edilmedi" }, { "It does not carry our signature, so nothing was installed.", "Bizim imzamızı taşımıyor, o yüzden hiçbir şey kurulmadı." }, { "Looking for updates...", "Güncelleme aranıyor..." }, { "Updating...", "Güncelleniyor..." }, { "The update was not installed", "Güncelleme kurulmadı" }, { "There is no room left on the disk.", "Diskte yer kalmadı." }, { "This one needs a newer disc. Download KroxOS anew; your files stay.", "Bunun için yeni kurulum dosyası lazım. KroxOS'u yeniden indir; dosyaların kalır." },
    { "Go back to the version before", "Önceki sürüme dön" }, { "Go back to the version before?", "Önceki sürüme dönülsün mü?" }, { "Your files stay. It happens at the next start.", "Dosyaların kalır. Bir sonraki açılışta olur." }, { "The version before comes back", "Önceki sürüm geri geliyor" }, { "Update ready", "Güncelleme var" },
    /* installer */
    { "Welcome, %s!  %s", "Hoş geldin %s!  %s" },
    { "You", "Sen" },
    { "Disk", "Disk" },
    { "Install", "Kurulum" }, { "Install it", "Kur" },
    { "Update", "Güncelle" },
    { "Next", "İleri" },
    { "Close", "Kapat" },
    { "Later", "Sonra" },
    { "KroxOS is being installed", "KroxOS kuruluyor" },
    { "What shall we call you?", "Sana ne diyelim?" },
    { "The computer gets this name too.", "Bilgisayarın adı da bu olacak." },
    { "Pick your colours", "Rengini seç" },
    { "It changes at once. You can change it later in Settings.", "Hemen değişir. Sonra Ayarlar'dan da değiştirebilirsin." },
    { "Where does it go?", "Nereye kurulsun?" },
    { "Yes, install on this virtual disk", "Evet, bu sanal diske kur" },
    { "Do not close the virtual machine until it is done.", "Bitene kadar sanal makineyi kapatma." },
    { "Empty virtual disk, %.0f GB", "Boş sanal disk, %.0f GB" },
    { "KroxOS is copied to it, and what you save stays there. On your computer it is one file next to the start script; the file grows only as you fill it. The real disks of your computer are not touched.", "KroxOS buraya kopyalanır, kaydettiklerin de burada kalır. Bilgisayarında bu disk, açma betiğinin yanında duran tek bir dosya; sadece doldurdukça büyür. Bilgisayarının gerçek disklerine dokunulmaz." },
    { "An installation that was not finished", "Yarım kalmış bir kurulum" },
    { "The virtual disk was started on, but the copy did not end. It is made anew.", "Sanal diske kurulum başlamış ama bitmemiş. Baştan yapılacak." },
    { "KroxOS %s is on the virtual disk", "Sanal diskte KroxOS %s var" },
    { "The system is replaced by the one on this disc. Your files, programs and settings stay.", "Sistem bu diskteki sürümle değişir. Dosyaların, programların ve ayarların kalır." },
    { "KroxOS is installed already", "KroxOS zaten kurulu" },
    { "You are using it right now.", "Şu an onu kullanıyorsun." },
    { "The disc is not there", "Kurulum diski yok" },
    { "The installer reads KroxOS from its disc. Start again with the first line of the menu.", "Sihirbaz KroxOS'u kendi diskinden okur. Menünün ilk satırıyla yeniden başlat." },
    { "The virtual disk is too small", "Sanal disk çok küçük" },
    { "At least 12 GB are needed.", "En az 12 GB lazım." },
    { "There is something on the virtual disk", "Sanal diskte bir şeyler var" },
    { "The installer only uses an empty disk, so nothing was touched.", "Sihirbaz sadece boş disk kullanır, o yüzden hiçbir şeye dokunulmadı." },
    { "There is no virtual disk", "Sanal disk yok" },
    { "The start script krox-ac.sh makes one. Real disks are never offered here.", "Onu krox-ac.sh betiği oluşturur. Gerçek diskler burada asla gösterilmez." },
    { "Preparing the disk", "Disk hazırlanıyor" },
    { "Copying KroxOS", "KroxOS kopyalanıyor" },
    { "Checking every byte", "Her bayt kontrol ediliyor" },
    { "Last touches", "Son dokunuşlar" },
    { "Ready, %s!", "Hazır, %s!" },
    { "The update is done", "Güncelleme bitti" },
    { "Every byte was read back and compared. Restart now: from then on KroxOS starts from its own disk and your files stay.", "Her bayt geri okunup karşılaştırıldı. Şimdi yeniden başlat: artık KroxOS kendi diskinden açılır ve dosyaların kalır." },
    { "It did not work", "Olmadı" },
    { "What was written is not what was read. The disc file or the disk of your computer may be damaged.", "Yazılanla okunan aynı değil. İndirdiğin dosya ya da bilgisayarının diski bozuk olabilir." },
    { "The virtual disk could not be written. Is there room left on your computer? KroxOS needs about 4 GB.", "Sanal diske yazılamadı. Bilgisayarında yer kaldı mı? KroxOS'a yaklaşık 4 GB lazım." },
    { "The virtual disk changed in the meantime. Start the installer again.", "Bu arada sanal disk değişti. Sihirbazı yeniden aç." },
};
static int krox_lang = -1;                     /* 1: Turkish */
static inline void krox_lang_load(void) { const char *e = getenv("KROX_LANG"); krox_lang = e ? !strcmp(e, "tr") : krox_look().tr; }
static inline __attribute__((format_arg(1))) const char *T(const char *s) {
    if (krox_lang < 0) krox_lang_load();
    if (krox_lang && s) for (size_t i = 0; i < sizeof krox_words / sizeof *krox_words; i++) if (!strcmp(s, krox_words[i][0])) return krox_words[i][1];
    return s;
}
#endif
