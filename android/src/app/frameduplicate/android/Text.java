package app.frameduplicate.android;

/** Everything the app says, in English and Turkish */
enum Text {
    TITLE("Frame Generation", "Kare Üretimi"),
    SUB("Make any game look smoother.", "Her oyunu daha akıcı göster."),
    RUNNING("Running", "Çalışıyor"),
    PERMISSIONS("PERMISSIONS", "İZİNLER"),
    OVERLAY("Show pictures above the game", "Oyunun üstünde gösterme"),
    OVERLAY_SUB("In the list that opens, choose FrameDuplicate and turn it on. Touches go through to the game. It cannot read your screen's text.",
            "Açılan listeden FrameDuplicate'i seç ve aç. Dokunuşlar oyuna geçer. Ekranındaki yazıları okuyamaz."),
    RESTRICTED("Is the switch greyed out? Open App info, tap ⋮ at the top right, then \"Allow restricted settings\". Android does this for apps from outside the Play Store.",
            "Anahtar gri mi? Uygulama bilgilerini aç, sağ üstte ⋮ simgesine, sonra \"Kısıtlanmış ayarlara izin ver\"e dokun. Android bunu Play Store dışından gelen uygulamalarda yapar."),
    APP_INFO("App info", "Uygulama bilgileri"),
    NOTIFICATIONS("Notifications", "Bildirimler"),
    NOTIFICATIONS_SUB("To stop from inside the game", "Oyunun içindeyken durdurmak için"),
    ALLOW("Allow", "İzin ver"),
    MULTIPLIER("MULTIPLIER", "ÇARPAN"),
    AUTO("Auto", "Otomatik"),
    AUTO_HINT("One picture for every refresh of your display (%d FPS).", "Ekranının her yenilemesine bir kare (%d FPS)."),
    FIXED_HINT("Times the game's FPS, up to your display's %d Hz. Start with 2x.", "Oyunun FPS'inin katı, en fazla ekranının %d Hz'i kadar. 2x ile başla."),
    HALF("Auto at half rate", "Otomatikte yarı hız"),
    HALF_SUB("60 on a 120 Hz display. Less heat, longer battery.", "120 Hz ekranda 60 kare. Daha az ısınma, daha uzun pil."),
    FPS("Show FPS in the game", "Oyunda FPS göster"),
    START("Start", "Başlat"),
    STOP("Stop", "Durdur"),
    START_HINT("Android asks each time: choose \"A single app\", then your game.", "Android her seferinde sorar: \"Tek bir uygulama\"yı, sonra oyununu seç."),
    NEEDS_OVERLAY("First allow the pictures above the game.", "Önce oyunun üstünde göstermeye izin ver."),
    GAME("game", "oyun"),
    SCREEN("on screen", "ekranda"),
    ASIDE("The game already runs at your display's speed. FrameDuplicate stepped aside and comes back when the FPS drops.",
            "Oyun zaten ekranının hızında çalışıyor. FrameDuplicate kenara çekildi, FPS düşünce kendiliğinden geri gelir."),
    WHOLE_SCREEN("The whole screen was chosen. Press Start again and choose \"A single app\", then your game.",
            "Bütün ekran seçildi. Yeniden Başlat'a bas, \"Tek bir uygulama\"yı, sonra oyununu seç."),
    ENGINE("The graphics chip refused: ", "Ekran kartı kabul etmedi: "),
    OVERLAY_GONE("The permission to show pictures above the game was turned off.", "Oyunun üstünde gösterme izni kapatıldı."),
    CAPTURE_FAILED("Android did not allow the capture. Press Start again.", "Android yakalamaya izin vermedi. Yeniden Başlat'a bas."),
    CHANNEL("While running", "Çalışırken"),
    NOTE("Generating pictures. Tap to open.", "Kare üretiyor. Açmak için dokun."),
    UPDATE_CHANNEL("Updates", "Güncellemeler"),
    UPDATED("Updated to version %s. Tap to open.", "%s sürümüne güncellendi. Açmak için dokun."),
    UPDATE_TITLE("Version %s is ready", "%s sürümü hazır"),
    UPDATE_BODY("FrameDuplicate downloads and checks it, then Android asks you to confirm. Your settings stay.",
            "FrameDuplicate onu indirir ve denetler, sonra Android onayını ister. Ayarların kalır."),
    UPDATE_NOW("Update now", "Şimdi güncelle"),
    UPDATE_LOADING("Downloading… %d%%", "İndiriliyor… %%%d"),
    UPDATE_CONFIRM("Confirm in Android's window", "Android'in penceresinde onayla"),
    UPDATE_FAILED("The update did not work. You can download it from the website.", "Güncelleme olmadı. Siteden indirebilirsin."),
    WEBSITE("Open website", "Siteyi aç"),
    CHECK("Check for updates", "Güncellemeleri denetle"),
    CHECKING("Checking…", "Denetleniyor…"),
    CURRENT("You have the newest version", "En yeni sürümü kullanıyorsun"),
    OLD_TITLE("Old versions", "Eski sürümler"),
    OLD_FOUND("%s is still installed. It is no longer needed.", "%s hâlâ yüklü. Artık gerekmiyor."),
    OLD_REMOVE("Uninstall", "Kaldır"),
    OLD_NONE("No old version is installed. Android does not let apps see other downloads: old FrameDuplicate files (.apk) are in Downloads, delete them there.",
            "Yüklü eski sürüm yok. Android uygulamalara başka indirmeleri göstermez: eski FrameDuplicate dosyaları (.apk) İndirilenler'dedir, oradan sil."),
    OLD_DOWNLOADS("Open Downloads", "İndirilenler'i aç");

    private final String en, tr;

    Text(String en, String tr) {
        this.en = en;
        this.tr = tr;
    }

    String in(boolean turkish) {
        return turkish ? tr : en;
    }
}
