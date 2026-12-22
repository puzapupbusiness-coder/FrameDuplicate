<p align="center"><img src="docs/icon.png" width="110" alt="FrameDuplicate simgesi"></p>
<h1 align="center">FrameDuplicate</h1>
<p align="center">Windows, Mac ve Android'de her oyun ve pencere için kare üretimi.</p>
<p align="center"><a href="README.md">English</a> · <b>Türkçe</b></p>

FrameDuplicate oyunun penceresini yakalar, görüntüdeki her şeyin nasıl hareket ettiğini hesaplar ve gerçek karelerin
arasına yeni kareler koyar. Böylece 40 FPS'te çalışan bir oyun, 120 veya 240 Hz bir ekranda daha akıcı görünür.

Oyuna dışarıdan bakar. Oyunun içine hiçbir şey eklemez, dosyalarını değiştirmez.

![Örnek verilerle Windows paneli](docs/panel.png)

## İndir

En yeni sürüm **[Releases](../../releases/latest)** sayfasında.

| Sistem | Dosya | Gereken |
|---|---|---|
| Windows | `FrameDuplicate-Windows.zip` | Windows 10 (2004) veya 11, 64 bit, DirectX 11 ekran kartı |
| Mac | `FrameDuplicate-Mac.dmg` | macOS 14 veya üstü, Apple işlemci veya Intel |
| Android | `FrameDuplicate-Android.apk` | Android 14 veya üstü, güçlü bir grafik işlemci, root gerekmez (ilk sürüm) |

Programlar ücretli bir sertifikayla imzalı değil, bu yüzden iki sistem de ilk açılışta uyarı gösterir.

### Windows

1. Zip'i aç, `FrameDuplicate.exe` dosyasını çalıştır. SmartScreen çıkarsa **Ek bilgi → Yine de çalıştır**.
2. Oyunu **kenarlıksız pencere** moduna al.
3. Pencereyi ve çarpanı seç, **Başlat**'a bas.

### Mac

1. DMG'yi aç, FrameDuplicate'i Applications klasörüne sürükle.
2. Aç. macOS engellerse **Sistem Ayarları → Gizlilik ve Güvenlik → Yine de Aç**.
3. **Ekran Kaydı** iznini ver, sonra programı kapatıp yeniden aç.
4. Pencereyi ve çarpanı seç, **Başlat**'a bas.

### Android

1. APK'yı telefonda aç ve yüklemeye izin ver.
2. Uygulamadaki adımları izle. Dokunuşların oyuna geçmesi için erişilebilirlik izni gerekir. Düğme griyse
   **Uygulama bilgisi → ⋮ → Kısıtlanmış ayarlara izin ver**.
3. **Başlat**'a bas, **Tek bir uygulama**'yı ve oyununu seç.

### Güncelleme

4.36'dan itibaren FrameDuplicate yeni sürüm çıkınca haber verir. **Şimdi güncelle**'ye bas: yeni sürümü indirir, kontrol
eder ve ayarlarınla yeniden açılır. Mac'te sonrasında **Ekran Kaydı** iznini yeniden ver.
Daha eski sürümler (4.35 ve FrameBoost) bunu yapamaz, en yeni sürümü bir kez elle indir.

Yeni sürüm var mı diye her açılışta GitHub'a sorar. Senin veya oyunların hakkında bilgi göndermez.

### Kısayollar

| | Windows | Mac |
|---|---|---|
| Öndeki pencere için başlat veya durdur | `Ctrl+Alt+F` | `⌃⌥F` |
| FPS'i göster veya gizle | `Ctrl+Alt+O` | `⌃⌥O` |

## Özellikler

- **2x, 3x, 4x, 6x** veya **Otomatik**. Otomatik, ekranın her yenilemesine bir kare gösterir.
- **Sabit duran şeyler sabit kalır.** Nişangâh, eşya çubuğu, harita ve yazılar tanınır, dönerken görüntüyle sürüklenmez.
- **Sakin zamanlama.** Kısa bir takılmadan sonra görüntü sıçramaz, yumuşakça yetişir.
- **Akıllı yönetim.** Otomatik modda oyun zaten ekran kadar hızlıysa kenara çekilir. Ekran kartı doluysa hesabı hafifletir.

## Bilmen gerekenler

- **2x** ile başla. Daha yüksek çarpanlar hızlı harekette daha çok hata gösterir.
- Ara kareler hareketi daha akıcı **gösterir**. Oyunun tepki süresini kısaltmaz, biraz gecikme ekler.
- Program da ekran kartını kullanır. Oyun kartı tamamen dolduruyorsa oyunun kendi FPS'i düşebilir.
- Mac sürümü yeni ve Windows sürümünden çok daha az denendi.
- Hile koruma sistemlerinin nasıl davranacağına kimse garanti veremez. Çevrimiçi oyunlarda risk sana ait.

Derleme, klasörler ve çalışma şekli için [İngilizce sayfaya](README.md) bak.

## Lisans

[MIT](LICENSE). FrameDuplicate, [ElmujaFGen](https://github.com/Aboltus532/ElmujaFGen) (MIT) projesinden doğdu.
