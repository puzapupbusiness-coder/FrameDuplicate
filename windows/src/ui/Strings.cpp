#include "ui/Strings.h"

#include <cstring>

namespace {
int g_lang = 0;

const char* kCodes[kLanguageCount] = {"en", "tr", "de", "es", "fr", "pt", "it", "pl", "nl", "ru"};
const char* kNames[kLanguageCount] = {"English", "Türkçe", "Deutsch", "Español", "Français",
                                      "Português", "Italiano", "Polski", "Nederlands", "Русский"};

// order: en, tr, de, es, fr, pt, it, pl, nl, ru
const char* kText[S_COUNT][kLanguageCount] = {
    // S_TITLE
    {"Frame Generation", "Kare Üretimi", "Bildgenerierung", "Generación de fotogramas", "Génération d'images",
     "Geração de quadros", "Generazione fotogrammi", "Generowanie klatek", "Framegeneratie", "Генерация кадров"},
    // S_SUBTITLE
    {"Make any game or window look smoother.", "Herhangi bir oyunu ya da pencereyi daha akıcı göster.",
     "Lass jedes Spiel und jedes Fenster flüssiger aussehen.", "Haz que cualquier juego o ventana se vea más fluido.",
     "Rendez n'importe quel jeu ou fenêtre plus fluide.", "Deixe qualquer jogo ou janela mais fluido.",
     "Rendi più fluido qualsiasi gioco o finestra.", "Spraw, by każda gra i okno działały płynniej.",
     "Laat elke game of elk venster vloeiender ogen.", "Сделайте любую игру или окно плавнее."},
    // S_READY
    {"Ready", "Hazır", "Bereit", "Listo", "Prêt", "Pronto", "Pronto", "Gotowe", "Klaar", "Готово"},
    // S_RUNNING
    {"Running", "Çalışıyor", "Läuft", "Activo", "Actif", "Ativo", "Attivo", "Działa", "Actief", "Работает"},
    // S_STANDBY
    {"Standby", "Beklemede", "Bereitschaft", "En espera", "En veille", "Em espera", "In attesa", "Czuwanie", "Stand-by",
     "Ожидание"},
    // S_LEGACY_TITLE
    {"Leftover files from an older version", "Eski sürümden kalan dosyalar", "Reste einer älteren Version",
     "Archivos de una versión anterior", "Fichiers restants d'une ancienne version", "Arquivos de uma versão antiga",
     "File rimasti da una versione precedente", "Pozostałości starszej wersji", "Restbestanden van een oudere versie",
     "Остатки старой версии"},
    // S_LEGACY_BODY
    {"FrameBoost 1 installed OptiScaler into these games: %s. These files can cause glitches even when FrameBoost is closed.",
     "FrameBoost 1 bu oyunlara OptiScaler kurmuş: %s. Bu dosyalar FrameBoost kapalıyken bile görüntüyü bozabilir.",
     "FrameBoost 1 hat OptiScaler in diese Spiele installiert: %s. Diese Dateien können auch bei geschlossenem FrameBoost Bildfehler verursachen.",
     "FrameBoost 1 instaló OptiScaler en estos juegos: %s. Estos archivos pueden causar fallos incluso con FrameBoost cerrado.",
     "FrameBoost 1 a installé OptiScaler dans ces jeux : %s. Ces fichiers peuvent causer des bugs même quand FrameBoost est fermé.",
     "O FrameBoost 1 instalou o OptiScaler nestes jogos: %s. Esses arquivos podem causar falhas mesmo com o FrameBoost fechado.",
     "FrameBoost 1 ha installato OptiScaler in questi giochi: %s. Questi file possono causare problemi anche a FrameBoost chiuso.",
     "FrameBoost 1 zainstalował OptiScaler w tych grach: %s. Te pliki mogą powodować błędy nawet przy zamkniętym FrameBoost.",
     "FrameBoost 1 heeft OptiScaler in deze games gezet: %s. Deze bestanden kunnen ook met FrameBoost gesloten storingen geven.",
     "FrameBoost 1 установил OptiScaler в эти игры: %s. Эти файлы могут вызывать сбои даже при закрытом FrameBoost."},
    // S_CLEAN
    {"Clean up", "Temizle", "Aufräumen", "Limpiar", "Nettoyer", "Limpar", "Pulisci", "Wyczyść", "Opruimen", "Очистить"},
    // S_CLEANED
    {"Cleaned up", "Temizlendi", "Aufgeräumt", "Limpio", "Nettoyé", "Limpo", "Pulito", "Wyczyszczono", "Opgeruimd", "Очищено"},
    // S_LEGACY_OK
    {"Removed old files from %d game(s) and restored the originals.",
     "%d oyundan eski dosyalar silindi, orijinal dosyalar geri kondu.",
     "Alte Dateien aus %d Spiel(en) entfernt und die Originale wiederhergestellt.",
     "Se eliminaron los archivos antiguos de %d juego(s) y se restauraron los originales.",
     "Anciens fichiers supprimés de %d jeu(x), originaux restaurés.",
     "Arquivos antigos removidos de %d jogo(s) e originais restaurados.",
     "File vecchi rimossi da %d gioco/i e originali ripristinati.",
     "Usunięto stare pliki z %d gier i przywrócono oryginały.",
     "Oude bestanden uit %d game(s) verwijderd en originelen teruggezet.",
     "Старые файлы удалены из игр: %d, оригиналы восстановлены."},
    // S_LEGACY_PARTIAL
    {"%d game(s) cleaned, files are in use in %d. Close the game and reopen FrameDuplicate.",
     "%d oyun temizlendi, %d oyunda dosyalar kullanımda. Oyunu kapatıp FrameDuplicate'i yeniden aç.",
     "%d Spiel(e) bereinigt, in %d sind Dateien in Benutzung. Spiel schließen und FrameDuplicate neu öffnen.",
     "%d juego(s) limpio(s), en %d los archivos están en uso. Cierra el juego y vuelve a abrir FrameDuplicate.",
     "%d jeu(x) nettoyé(s), fichiers utilisés dans %d. Fermez le jeu et rouvrez FrameDuplicate.",
     "%d jogo(s) limpo(s), arquivos em uso em %d. Feche o jogo e abra o FrameDuplicate de novo.",
     "%d gioco/i puliti, in %d i file sono in uso. Chiudi il gioco e riapri FrameDuplicate.",
     "Wyczyszczono gier: %d, w %d pliki są w użyciu. Zamknij grę i otwórz FrameDuplicate ponownie.",
     "%d game(s) opgeruimd, in %d zijn bestanden in gebruik. Sluit de game en open FrameDuplicate opnieuw.",
     "Очищено игр: %d, в %d файлы заняты. Закройте игру и откройте FrameDuplicate снова."},
    // S_BYPASS
    {"The window already runs at %.0f FPS (display %.0f Hz). Extra frames would not make it smoother, so FrameDuplicate stepped aside. It turns back on by itself when the FPS drops.",
     "Pencere zaten %.0f FPS'te çalışıyor (ekran %.0f Hz). Ara kare burada akıcılık katmaz, bu yüzden FrameDuplicate kenara çekildi. FPS düşünce kendiliğinden devreye girer.",
     "Das Fenster läuft bereits mit %.0f FPS (Bildschirm %.0f Hz). Zusätzliche Bilder machen es nicht flüssiger, daher hält sich FrameDuplicate zurück. Sinkt die FPS, schaltet es sich wieder ein.",
     "La ventana ya va a %.0f FPS (pantalla de %.0f Hz). Más fotogramas no la harían más fluida, así que FrameDuplicate se aparta. Se reactiva solo cuando bajan los FPS.",
     "La fenêtre tourne déjà à %.0f FPS (écran %.0f Hz). Des images en plus ne la rendraient pas plus fluide, FrameDuplicate se met donc en retrait. Il se réactive tout seul si les FPS baissent.",
     "A janela já roda a %.0f FPS (tela de %.0f Hz). Quadros extras não deixariam mais fluido, então o FrameDuplicate se afastou. Ele volta sozinho quando o FPS cair.",
     "La finestra gira già a %.0f FPS (schermo %.0f Hz). Fotogrammi extra non la renderebbero più fluida, quindi FrameDuplicate si fa da parte. Si riattiva da solo quando gli FPS calano.",
     "Okno działa już w %.0f FPS (ekran %.0f Hz). Dodatkowe klatki nie poprawią płynności, więc FrameDuplicate się wycofał. Włączy się sam, gdy FPS spadnie.",
     "Het venster draait al op %.0f FPS (scherm %.0f Hz). Extra frames maken het niet vloeiender, dus FrameDuplicate doet een stap opzij. Het gaat vanzelf weer aan als de FPS daalt.",
     "Окно уже работает на %.0f FPS (экран %.0f Гц). Дополнительные кадры не добавят плавности, поэтому FrameDuplicate отступил. Он включится сам, когда FPS упадёт."},
    // S_LBL_WINDOW
    {"capture", "yakalama", "Fenster", "ventana", "fenêtre", "janela", "finestra", "okno", "venster", "окно"},
    // S_LBL_SCREEN
    {"output", "çıkış", "auf dem Bildschirm", "en pantalla", "à l'écran", "na tela", "sullo schermo", "na ekranie", "op scherm",
     "на экране"},
    // S_FALLBACK
    {"The chosen multiplier does not fit, so Auto pacing is used.", "Seçilen çarpan sığmadığı için Otomatik akış kullanılıyor.",
     "Der gewählte Faktor passt nicht, daher wird der automatische Takt genutzt.",
     "El multiplicador elegido no cabe, así que se usa el ritmo automático.",
     "Le multiplicateur choisi ne tient pas, le rythme automatique est utilisé.",
     "O multiplicador escolhido não cabe, então o ritmo automático é usado.",
     "Il moltiplicatore scelto non ci sta, quindi si usa il ritmo automatico.",
     "Wybrany mnożnik się nie mieści, więc używane jest tempo automatyczne.",
     "De gekozen factor past niet, dus het automatische ritme wordt gebruikt.",
     "Выбранный множитель не помещается, поэтому используется автоматический темп."},
    // S_PICK
    {"CHOOSE A WINDOW", "PENCERE SEÇ", "FENSTER WÄHLEN", "ELIGE UNA VENTANA", "CHOISIR UNE FENÊTRE", "ESCOLHA UMA JANELA",
     "SCEGLI UNA FINESTRA", "WYBIERZ OKNO", "KIES EEN VENSTER", "ВЫБЕРИТЕ ОКНО"},
    // S_OPEN_COUNT
    {"%d open", "%d açık", "%d offen", "%d abiertas", "%d ouvertes", "%d abertas", "%d aperte", "otwarte: %d", "%d open", "открыто: %d"},
    // S_NO_WINDOWS
    {"No open windows. Open your game, the list refreshes by itself.", "Açık pencere yok. Oyunu aç, liste kendiliğinden yenilenir.",
     "Keine offenen Fenster. Starte dein Spiel, die Liste aktualisiert sich selbst.",
     "No hay ventanas abiertas. Abre tu juego, la lista se actualiza sola.",
     "Aucune fenêtre ouverte. Lancez votre jeu, la liste se met à jour toute seule.",
     "Nenhuma janela aberta. Abra o jogo, a lista se atualiza sozinha.",
     "Nessuna finestra aperta. Avvia il gioco, l'elenco si aggiorna da solo.",
     "Brak otwartych okien. Uruchom grę, lista odświeży się sama.",
     "Geen open vensters. Start je game, de lijst ververst vanzelf.",
     "Нет открытых окон. Запустите игру, список обновится сам."},
    // S_MINIMIZED
    {"minimized", "simge durumunda", "minimiert", "minimizada", "réduite", "minimizada", "ridotta", "zminimalizowane", "geminimaliseerd",
     "свёрнуто"},
    // S_MULT
    {"MULTIPLIER", "ÇARPAN", "FAKTOR", "MULTIPLICADOR", "MULTIPLICATEUR", "MULTIPLICADOR", "MOLTIPLICATORE", "MNOŻNIK", "FACTOR", "МНОЖИТЕЛЬ"},
    // S_AUTO
    {"Auto", "Otomatik", "Auto", "Auto", "Auto", "Auto", "Auto", "Auto", "Auto", "Авто"},
    // S_HINT_RUNNING
    {"Stop first to change the multiplier.", "Çarpanı değiştirmek için önce durdur.", "Zum Ändern des Faktors zuerst stoppen.",
     "Detén primero para cambiar el multiplicador.", "Arrêtez d'abord pour changer le multiplicateur.",
     "Pare primeiro para mudar o multiplicador.", "Ferma prima per cambiare il moltiplicatore.",
     "Najpierw zatrzymaj, aby zmienić mnożnik.", "Stop eerst om de factor te wijzigen.", "Сначала остановите, чтобы сменить множитель."},
    // S_HINT_AUTO
    {"Puts a frame on every refresh of your display (%.0f FPS). Smooth at any FPS.",
     "Ekranının her yenilemesine bir kare koyar (%.0f FPS). Her FPS'te akıcı.",
     "Ein Bild für jede Bildwiederholung deines Bildschirms (%.0f FPS). Flüssig bei jeder FPS.",
     "Un fotograma en cada refresco de tu pantalla (%.0f FPS). Fluido con cualquier FPS.",
     "Une image à chaque rafraîchissement de l'écran (%.0f FPS). Fluide à tous les FPS.",
     "Um quadro a cada atualização da tela (%.0f FPS). Fluido em qualquer FPS.",
     "Un fotogramma per ogni aggiornamento dello schermo (%.0f FPS). Fluido con qualsiasi FPS.",
     "Klatka przy każdym odświeżeniu ekranu (%.0f FPS). Płynnie przy każdym FPS.",
     "Een frame bij elke verversing van je scherm (%.0f FPS). Vloeiend bij elke FPS.",
     "Кадр на каждое обновление экрана (%.0f FPS). Плавно при любом FPS."},
    // S_HINT_X2
    {"Recommended. One generated frame per real frame, lower latency. For best results cap the game at %.0f FPS.",
     "Önerilen. Her kareye bir ara kare, gecikme daha az. En iyisi için oyunu %.0f FPS'e sınırla.",
     "Empfohlen. Ein Zwischenbild pro echtem Bild, weniger Verzögerung. Am besten das Spiel auf %.0f FPS begrenzen.",
     "Recomendado. Un fotograma generado por cada real, menos latencia. Para mejores resultados limita el juego a %.0f FPS.",
     "Recommandé. Une image générée par image réelle, moins de latence. Pour un meilleur résultat, limitez le jeu à %.0f FPS.",
     "Recomendado. Um quadro gerado por quadro real, menos atraso. Para melhor resultado, limite o jogo a %.0f FPS.",
     "Consigliato. Un fotogramma generato per ogni reale, meno latenza. Per risultati migliori limita il gioco a %.0f FPS.",
     "Zalecane. Jedna klatka pośrednia na każdą prawdziwą, mniejsze opóźnienie. Najlepiej ogranicz grę do %.0f FPS.",
     "Aanbevolen. Eén gegenereerd frame per echt frame, minder vertraging. Begrens de game voor het beste resultaat op %.0f FPS.",
     "Рекомендуется. Один промежуточный кадр на каждый настоящий, меньше задержка. Лучше ограничить игру до %.0f FPS."},
    // S_HINT_X3
    {"Two generated frames per real frame, for very low FPS. For best results cap the game at %.0f FPS.",
     "Her kareye iki ara kare, çok düşük FPS için. En iyisi için oyunu %.0f FPS'e sınırla.",
     "Zwei Zwischenbilder pro echtem Bild, für sehr niedrige FPS. Am besten das Spiel auf %.0f FPS begrenzen.",
     "Dos fotogramas generados por cada real, para FPS muy bajos. Para mejores resultados limita el juego a %.0f FPS.",
     "Deux images générées par image réelle, pour des FPS très bas. Pour un meilleur résultat, limitez le jeu à %.0f FPS.",
     "Dois quadros gerados por quadro real, para FPS muito baixo. Para melhor resultado, limite o jogo a %.0f FPS.",
     "Due fotogrammi generati per ogni reale, per FPS molto bassi. Per risultati migliori limita il gioco a %.0f FPS.",
     "Dwie klatki pośrednie na każdą prawdziwą, dla bardzo niskich FPS. Najlepiej ogranicz grę do %.0f FPS.",
     "Twee gegenereerde frames per echt frame, voor zeer lage FPS. Begrens de game voor het beste resultaat op %.0f FPS.",
     "Два промежуточных кадра на каждый настоящий, для очень низкого FPS. Лучше ограничить игру до %.0f FPS."},
    // S_HINT_XN
    {"%d generated frames per real frame, for very low FPS. More artifacts in fast motion. Best with the game capped at %.0f FPS.",
     "Her kareye %d ara kare, çok düşük FPS için. Hızlı harekette daha çok bozulma olur. En iyisi oyunu %.0f FPS'e sınırlamak.",
     "%d Zwischenbilder pro echtem Bild, für sehr niedrige FPS. Mehr Artefakte bei schneller Bewegung. Am besten das Spiel auf %.0f FPS begrenzen.",
     "%d fotogramas generados por cada real, para FPS muy bajos. Más artefactos en movimiento rápido. Mejor con el juego limitado a %.0f FPS.",
     "%d images générées par image réelle, pour des FPS très bas. Plus d'artefacts en mouvement rapide. Idéal avec le jeu limité à %.0f FPS.",
     "%d quadros gerados por quadro real, para FPS muito baixo. Mais artefatos em movimento rápido. Melhor com o jogo limitado a %.0f FPS.",
     "%d fotogrammi generati per ogni reale, per FPS molto bassi. Più artefatti nei movimenti veloci. Meglio con il gioco limitato a %.0f FPS.",
     "%d klatki pośrednie na każdą prawdziwą, dla bardzo niskich FPS. Więcej artefaktów przy szybkim ruchu. Najlepiej z grą ograniczoną do %.0f FPS.",
     "%d gegenereerde frames per echt frame, voor zeer lage FPS. Meer artefacten bij snelle beweging. Het best met de game begrensd op %.0f FPS.",
     "%d промежуточных кадров на каждый настоящий, для очень низкого FPS. Больше артефактов при быстром движении. Лучше ограничить игру до %.0f FPS."},
    // S_STOP
    {"Stop", "Durdur", "Stoppen", "Detener", "Arrêter", "Parar", "Ferma", "Zatrzymaj", "Stoppen", "Стоп"},
    // S_START
    {"Start", "Başlat", "Starten", "Iniciar", "Démarrer", "Iniciar", "Avvia", "Uruchom", "Starten", "Старт"},
    // S_PICK_FIRST
    {"Choose a window first", "Önce bir pencere seç", "Zuerst ein Fenster wählen", "Primero elige una ventana",
     "Choisissez d'abord une fenêtre", "Escolha uma janela primeiro", "Prima scegli una finestra", "Najpierw wybierz okno",
     "Kies eerst een venster", "Сначала выберите окно"},
    // S_ADVANCED
    {"Advanced settings", "Gelişmiş ayarlar", "Erweiterte Einstellungen", "Ajustes avanzados", "Réglages avancés",
     "Configurações avançadas", "Impostazioni avanzate", "Ustawienia zaawansowane", "Geavanceerde instellingen",
     "Дополнительные настройки"},
    // S_SMART
    {"Smart mode", "Akıllı mod", "Smart-Modus", "Modo inteligente", "Mode intelligent", "Modo inteligente", "Modalità smart",
     "Tryb inteligentny", "Slimme modus", "Умный режим"},
    // S_SMART_SUB
    {"Step aside when the game is already fast", "Oyun zaten hızlıysa kenara çekil", "Zurückhalten, wenn das Spiel schon schnell ist",
     "Apartarse si el juego ya va rápido", "Se retirer si le jeu est déjà rapide", "Afastar-se se o jogo já está rápido",
     "Farsi da parte se il gioco è già veloce", "Wycofaj się, gdy gra jest już szybka", "Opzij gaan als de game al snel is",
     "Отступать, если игра уже быстрая"},
    // S_LOWLAT
    {"Low latency", "Düşük gecikme", "Geringe Latenz", "Baja latencia", "Faible latence", "Baixa latência", "Bassa latenza",
     "Niskie opóźnienie", "Lage latentie", "Низкая задержка"},
    // S_LOWLAT_SUB
    {"Predict frames for faster response", "Ara kareyi tahmin et, daha hızlı tepki", "Bilder vorhersagen für schnellere Reaktion",
     "Predecir fotogramas para responder más rápido", "Prédire les images pour réagir plus vite", "Prever quadros para resposta mais rápida",
     "Prevedere i fotogrammi per una risposta più rapida", "Przewiduj klatki dla szybszej reakcji", "Frames voorspellen voor snellere reactie",
     "Предсказывать кадры для быстрого отклика"},
    // S_HALF
    {"Auto at half rate", "Otomatikte yarı hız", "Auto mit halber Rate", "Auto a media velocidad", "Auto à mi-vitesse", "Auto pela metade",
     "Auto a metà frequenza", "Auto z połową klatek", "Auto op halve snelheid", "Авто на половине частоты"},
    // S_HALF_SUB
    {"120 on a 240 Hz display, half the GPU work", "240 Hz ekranda 120 kare, ekran kartına yarı yük", "120 bei 240 Hz, halbe GPU-Last",
     "120 en una pantalla de 240 Hz, mitad de GPU", "120 sur un écran 240 Hz, moitié moins de GPU", "120 numa tela de 240 Hz, metade da GPU",
     "120 su uno schermo a 240 Hz, metà GPU", "120 na ekranie 240 Hz, połowa pracy GPU", "120 op een 240Hz-scherm, half zoveel GPU",
     "120 на экране 240 Гц, вдвое меньше нагрузки"},
    // S_PROTECT
    {"Protect game FPS", "Oyunun FPS'ini koru", "Spiel-FPS schützen", "Proteger los FPS del juego", "Protéger les FPS du jeu",
     "Proteger o FPS do jogo", "Proteggi gli FPS del gioco", "Chroń FPS gry", "Game-FPS beschermen", "Беречь FPS игры"},
    // S_PROTECT_SUB
    {"Give the game priority on the GPU", "Ekran kartında oyuna öncelik ver", "Dem Spiel Vorrang auf der GPU geben",
     "Dar prioridad al juego en la GPU", "Donner la priorité au jeu sur le GPU", "Dar prioridade ao jogo na GPU",
     "Dai priorità al gioco sulla GPU", "Daj grze pierwszeństwo na GPU", "Geef de game voorrang op de GPU",
     "Отдавать игре приоритет на видеокарте"},
    // S_STATS
    {"In-game FPS overlay", "Oyun içinde FPS paneli", "FPS-Anzeige im Spiel", "Contador de FPS en el juego", "Compteur de FPS en jeu",
     "Contador de FPS no jogo", "Contatore FPS in gioco", "Licznik FPS w grze", "FPS-teller in de game", "Счётчик FPS в игре"},
    // S_VRR
    {"G-Sync / FreeSync", "G-Sync / FreeSync", "G-Sync / FreeSync", "G-Sync / FreeSync", "G-Sync / FreeSync", "G-Sync / FreeSync",
     "G-Sync / FreeSync", "G-Sync / FreeSync", "G-Sync / FreeSync", "G-Sync / FreeSync"},
    // S_VRR_SUB
    {"For variable refresh rate monitors", "Değişken yenileme hızlı monitörler için", "Für Monitore mit variabler Bildrate",
     "Para monitores con frecuencia variable", "Pour les écrans à fréquence variable", "Para monitores com taxa variável",
     "Per monitor a frequenza variabile", "Do monitorów ze zmiennym odświeżaniem", "Voor monitoren met variabele verversing",
     "Для мониторов с переменной частотой"},
    // S_SAMPLES
    {"Save sample frames", "Örnek kareleri kaydet", "Beispielbilder speichern", "Guardar fotogramas de ejemplo",
     "Enregistrer des images d'exemple", "Salvar quadros de exemplo", "Salva fotogrammi di esempio", "Zapisuj przykładowe klatki",
     "Voorbeeldframes opslaan", "Сохранять примеры кадров"},
    // S_SAMPLES_SUB
    {"A few frames to the logs folder, to find artifacts", "Hataları bulmak için logs klasörüne birkaç kare",
     "Einige Bilder in den Ordner logs, um Artefakte zu finden", "Algunos fotogramas en la carpeta logs para hallar artefactos",
     "Quelques images dans le dossier logs pour trouver les artefacts", "Alguns quadros na pasta logs para achar artefatos",
     "Alcuni fotogrammi nella cartella logs per trovare artefatti", "Kilka klatek do folderu logs, by znaleźć artefakty",
     "Enkele frames in de map logs om artefacten te vinden", "Несколько кадров в папку logs для поиска артефактов"},
    // S_SCENE_OPEN
    {"Open test scene (30 FPS)", "Deneme sahnesi aç (30 FPS)", "Testszene öffnen (30 FPS)", "Abrir escena de prueba (30 FPS)",
     "Ouvrir la scène de test (30 FPS)", "Abrir cena de teste (30 FPS)", "Apri scena di prova (30 FPS)", "Otwórz scenę testową (30 FPS)",
     "Testscène openen (30 FPS)", "Открыть тестовую сцену (30 FPS)"},
    // S_SCENE_CLOSE
    {"Close test scene", "Deneme sahnesini kapat", "Testszene schließen", "Cerrar escena de prueba", "Fermer la scène de test",
     "Fechar cena de teste", "Chiudi scena di prova", "Zamknij scenę testową", "Testscène sluiten", "Закрыть тестовую сцену"},
    // S_FOOTER
    {"Run the game in borderless windowed mode. Ctrl+Alt+F starts and stops.",
     "Oyunu kenarlıksız pencere modunda aç. Ctrl+Alt+F başlatır ve durdurur.",
     "Spiel im randlosen Fenstermodus starten. Strg+Alt+F startet und stoppt.",
     "Ejecuta el juego en ventana sin bordes. Ctrl+Alt+F inicia y detiene.",
     "Lancez le jeu en fenêtré sans bordure. Ctrl+Alt+F démarre et arrête.",
     "Rode o jogo em janela sem bordas. Ctrl+Alt+F inicia e para.",
     "Avvia il gioco in finestra senza bordi. Ctrl+Alt+F avvia e ferma.",
     "Uruchom grę w trybie okna bez ramki. Ctrl+Alt+F włącza i wyłącza.",
     "Speel in randloos venstermodus. Ctrl+Alt+F start en stopt.",
     "Запускайте игру в окне без рамки. Ctrl+Alt+F запускает и останавливает."},
    // S_LANGUAGE
    {"Language", "Dil", "Sprache", "Idioma", "Langue", "Idioma", "Lingua", "Język", "Taal", "Язык"},
    // S_MSG_RUNNING
    {"Running. Press Ctrl+Alt+F to stop.", "Çalışıyor. Durdurmak için Ctrl+Alt+F.", "Läuft. Strg+Alt+F zum Stoppen.",
     "Activo. Pulsa Ctrl+Alt+F para detener.", "Actif. Ctrl+Alt+F pour arrêter.", "Ativo. Pressione Ctrl+Alt+F para parar.",
     "Attivo. Premi Ctrl+Alt+F per fermare.", "Działa. Naciśnij Ctrl+Alt+F, aby zatrzymać.", "Actief. Druk op Ctrl+Alt+F om te stoppen.",
     "Работает. Ctrl+Alt+F — остановить."},
    // S_MSG_CLOSED
    {"This window has closed. Choose another one.", "Bu pencere kapanmış. Başka birini seç.", "Dieses Fenster wurde geschlossen. Wähle ein anderes.",
     "Esta ventana se cerró. Elige otra.", "Cette fenêtre est fermée. Choisissez-en une autre.", "Esta janela foi fechada. Escolha outra.",
     "Questa finestra è stata chiusa. Scegline un'altra.", "To okno zostało zamknięte. Wybierz inne.", "Dit venster is gesloten. Kies een ander.",
     "Это окно закрыто. Выберите другое."},
    // S_MSG_FAILED
    {"Could not start: %s", "Başlatılamadı: %s", "Start fehlgeschlagen: %s", "No se pudo iniciar: %s", "Démarrage impossible : %s",
     "Não foi possível iniciar: %s", "Avvio non riuscito: %s", "Nie udało się uruchomić: %s", "Starten mislukt: %s", "Не удалось запустить: %s"},
    // S_TRAY_OPEN
    {"Open panel", "Paneli aç", "Fenster öffnen", "Abrir panel", "Ouvrir le panneau", "Abrir painel", "Apri pannello", "Otwórz panel",
     "Paneel openen", "Открыть панель"},
    // S_TRAY_STOP
    {"Stop", "Durdur", "Stoppen", "Detener", "Arrêter", "Parar", "Ferma", "Zatrzymaj", "Stoppen", "Остановить"},
    // S_TRAY_LOGS
    {"Open log folder", "Kayıt klasörünü aç", "Protokollordner öffnen", "Abrir carpeta de registros", "Ouvrir le dossier des journaux",
     "Abrir pasta de logs", "Apri cartella log", "Otwórz folder logów", "Logmap openen", "Открыть папку журналов"},
    // S_TRAY_EXIT
    {"Exit", "Çıkış", "Beenden", "Salir", "Quitter", "Sair", "Esci", "Zakończ", "Afsluiten", "Выход"},
    // S_TRAY_IDLE
    {"Idle", "Beklemede", "Inaktiv", "Inactivo", "Inactif", "Inativo", "Inattivo", "Bezczynny", "Inactief", "Неактивно"},
    // S_TRAY_RUNNING
    {"Running: ", "Çalışıyor: ", "Läuft: ", "Activo: ", "Actif : ", "Ativo: ", "Attivo: ", "Działa: ", "Actief: ", "Работает: "},
    // S_OLD_TITLE
    {"Older versions found", "Eski sürümler bulundu", "Ältere Versionen gefunden", "Se encontraron versiones antiguas", "Anciennes versions trouvées", "Versões antigas encontradas", "Trovate versioni precedenti", "Znaleziono starsze wersje", "Oudere versies gevonden", "Найдены старые версии"},
    // S_OLD_BODY
    {"%d item(s), %.0f MB: earlier versions you downloaded. They are not needed any more.",
     "%d öğe, %.0f MB: daha önce indirdiğin eski sürümler. Artık gerekli değiller.",
     "%d Element(e), %.0f MB: früher heruntergeladene Versionen. Sie werden nicht mehr gebraucht.",
     "%d elemento(s), %.0f MB: versiones anteriores que descargaste. Ya no hacen falta.",
     "%d élément(s), %.0f Mo : versions précédentes téléchargées. Elles ne sont plus utiles.",
     "%d item(ns), %.0f MB: versões antigas que você baixou. Não são mais necessárias.",
     "%d elemento/i, %.0f MB: versioni precedenti scaricate. Non servono più.",
     "Elementy: %d, %.0f MB: wcześniej pobrane wersje. Nie są już potrzebne.",
     "%d item(s), %.0f MB: eerder gedownloade versies. Ze zijn niet meer nodig.",
     "Элементов: %d, %.0f МБ: ранее скачанные версии. Они больше не нужны."},
    // S_OLD_DELETE
    {"Move to Recycle Bin", "Geri Dönüşüm Kutusu'na taşı", "In den Papierkorb", "Mover a la papelera", "Mettre à la corbeille",
     "Mover para a Lixeira", "Sposta nel cestino", "Przenieś do kosza", "Naar de prullenbak", "В корзину"},
    // S_OLD_DONE
    {"Moved %d item(s) to the Recycle Bin.", "%d öğe Geri Dönüşüm Kutusu'na taşındı.", "%d Element(e) in den Papierkorb verschoben.",
     "%d elemento(s) movido(s) a la papelera.", "%d élément(s) mis à la corbeille.", "%d item(ns) movido(s) para a Lixeira.",
     "%d elemento/i spostati nel cestino.", "Przeniesiono do kosza: %d.", "%d item(s) naar de prullenbak verplaatst.",
     "Перемещено в корзину: %d."},
    // S_OV_BEFORE
    {"before", "önce", "vorher", "antes", "avant", "antes", "prima", "przed", "eerst", "до"},
    // S_OV_WARN
    {"Capture rate dropped. CAP measures frames received, not the game engine FPS.",
     "Yakalama hızı düştü. CAP, FrameDuplicate’e ulaşan kareleri ölçer. Oyun içi FPS farklı olabilir.",
     "Das Spiel verliert FPS, die GPU ist voll. VSync im Spiel ausschalten und die FPS etwas niedriger begrenzen.",
     "El juego perdió FPS, la GPU está llena. Desactiva el VSync del juego y limita los FPS un poco más bajo.",
     "Le jeu perd des FPS, le GPU est plein. Désactivez la VSync du jeu et limitez un peu plus ses FPS.",
     "O jogo perdeu FPS, a GPU está cheia. Desligue o VSync do jogo e limite o FPS um pouco mais baixo.",
     "Il gioco perde FPS, la GPU è piena. Disattiva il VSync del gioco e limita gli FPS un po' più in basso.",
     "Gra straciła FPS, GPU jest pełne. Wyłącz VSync w grze i ogranicz FPS trochę niżej.",
     "De game verliest FPS, de GPU zit vol. Zet VSync in de game uit en begrens de FPS iets lager.",
     "Игра потеряла FPS, видеокарта загружена. Выключите VSync в игре и ограничьте FPS чуть ниже."},
    // S_OV_MEASURING
    {"Measuring capture FPS...", "Yakalama hızı ölçülüyor...", "Eigene FPS des Spiels werden gemessen...",
     "Midiendo los FPS propios del juego...", "Mesure des FPS du jeu...", "Medindo o FPS do próprio jogo...",
     "Misuro gli FPS del gioco...", "Mierzenie FPS gry...", "FPS van de game meten...", "Измеряем FPS игры..."},
    // S_N_STOPPED
    {"FrameDuplicate stopped", "FrameDuplicate durdu", "FrameDuplicate gestoppt", "FrameDuplicate se detuvo", "FrameDuplicate s'est arrêté",
     "O FrameDuplicate parou", "FrameDuplicate si è fermato", "FrameDuplicate zatrzymany", "FrameDuplicate gestopt", "FrameDuplicate остановлен"},
    // S_N_WINCLOSED
    {"The window was closed.", "Pencere kapandı.", "Das Fenster wurde geschlossen.", "La ventana se cerró.", "La fenêtre a été fermée.",
     "A janela foi fechada.", "La finestra è stata chiusa.", "Okno zostało zamknięte.", "Het venster is gesloten.", "Окно закрыто."},
    // S_N_ERROR
    {"Stopped because of an error (see logs/elmujafgen.log).", "Bir hata yüzünden durdu (ayrıntı: logs/elmujafgen.log).",
     "Wegen eines Fehlers gestoppt (siehe logs/elmujafgen.log).", "Se detuvo por un error (ver logs/elmujafgen.log).",
     "Arrêté à cause d'une erreur (voir logs/elmujafgen.log).", "Parou por causa de um erro (veja logs/elmujafgen.log).",
     "Fermato per un errore (vedi logs/elmujafgen.log).", "Zatrzymano z powodu błędu (zob. logs/elmujafgen.log).",
     "Gestopt door een fout (zie logs/elmujafgen.log).", "Остановлено из-за ошибки (см. logs/elmujafgen.log)."},
    // S_N_CANT
    {"This window can't be captured", "Bu pencere yakalanamıyor", "Dieses Fenster kann nicht erfasst werden",
     "No se puede capturar esta ventana", "Impossible de capturer cette fenêtre", "Não é possível capturar esta janela",
     "Impossibile catturare questa finestra", "Nie można przechwycić tego okna", "Dit venster kan niet worden vastgelegd",
     "Это окно нельзя захватить"},
    // S_N_FAILED
    {"FrameDuplicate could not start", "FrameDuplicate başlatılamadı", "FrameDuplicate konnte nicht starten", "FrameDuplicate no pudo iniciar",
     "FrameDuplicate n'a pas pu démarrer", "O FrameDuplicate não pôde iniciar", "FrameDuplicate non è riuscito ad avviarsi",
     "Nie udało się uruchomić FrameDuplicate", "FrameDuplicate kon niet starten", "FrameDuplicate не удалось запустить"},
    // S_N_HOTKEYS
    {"Some hotkeys are used by another program. You can use the panel.",
     "Bazı kısayol tuşları başka bir programda kullanılıyor. Paneli kullanabilirsin.",
     "Einige Tastenkürzel werden von einem anderen Programm benutzt. Nutze das Fenster.",
     "Algunos atajos los usa otro programa. Puedes usar el panel.",
     "Certains raccourcis sont utilisés par un autre programme. Utilisez le panneau.",
     "Alguns atalhos estão em uso por outro programa. Use o painel.",
     "Alcune scorciatoie sono usate da un altro programma. Usa il pannello.",
     "Niektóre skróty są używane przez inny program. Użyj panelu.",
     "Sommige sneltoetsen worden door een ander programma gebruikt. Gebruik het paneel.",
     "Некоторые горячие клавиши заняты другой программой. Используйте панель."},
    // S_GPU_BUSY
    {"The game keeps the graphics card fully busy, so new frames could not be made in time and FrameDuplicate showed fewer frames than the game. The game is shown directly for now and FrameDuplicate tries again shortly. Lower the game's graphics or resolution to leave room.",
     "Oyun ekran kartını tamamen meşgul ediyor, ara kareler zamanında yapılamadı ve FrameDuplicate oyundan daha az kare gösterdi. Şimdilik oyun doğrudan gösteriliyor, FrameDuplicate birazdan tekrar deneyecek. Yer açmak için oyunun grafik ayarlarını veya çözünürlüğünü düşür.",
     "Das Spiel lastet die Grafikkarte voll aus, Zwischenbilder kamen nicht rechtzeitig und FrameDuplicate zeigte weniger Bilder als das Spiel. Das Spiel wird vorerst direkt gezeigt, FrameDuplicate versucht es gleich erneut. Senke Grafik oder Auflösung im Spiel.",
     "El juego mantiene la tarjeta gráfica al máximo, los fotogramas no llegaron a tiempo y FrameDuplicate mostraba menos que el juego. Por ahora se muestra el juego directamente y FrameDuplicate lo reintentará pronto. Baja los gráficos o la resolución del juego.",
     "Le jeu occupe entièrement la carte graphique, les images n'arrivaient pas à temps et FrameDuplicate en montrait moins que le jeu. Le jeu est affiché directement pour l'instant, FrameDuplicate réessaiera bientôt. Baisse les graphismes ou la résolution du jeu.",
     "O jogo ocupa toda a placa de vídeo, os quadros não ficaram prontos a tempo e o FrameDuplicate mostrava menos que o jogo. Por enquanto o jogo é mostrado direto e o FrameDuplicate tenta de novo em breve. Reduza gráficos ou resolução do jogo.",
     "Il gioco tiene la scheda video sempre occupata, i fotogrammi non arrivavano in tempo e FrameDuplicate ne mostrava meno del gioco. Per ora il gioco è mostrato direttamente e FrameDuplicate riproverà a breve. Abbassa grafica o risoluzione del gioco.",
     "Gra w pełni zajmuje kartę graficzną, klatki nie zdążyły powstać i FrameDuplicate pokazywał mniej klatek niż gra. Na razie gra jest pokazywana bezpośrednio, FrameDuplicate spróbuje ponownie za chwilę. Obniż grafikę lub rozdzielczość gry.",
     "De game houdt de videokaart volledig bezig, frames waren niet op tijd klaar en FrameDuplicate toonde minder dan de game. De game wordt nu direct getoond, FrameDuplicate probeert het zo opnieuw. Verlaag graphics of resolutie van de game.",
     "Игра полностью занимает видеокарту, кадры не успевали и FrameDuplicate показывал меньше кадров, чем игра. Пока игра показывается напрямую, FrameDuplicate скоро попробует снова. Снизьте графику или разрешение игры."},
    // S_FORCE
    {"Run even when the GPU is busy", "GPU dolu olsa bile çalıştır", "Auch bei voller GPU ausführen", "Ejecutar aunque la GPU esté llena",
     "Fonctionner même si le GPU est saturé", "Rodar mesmo com a GPU cheia", "Funziona anche con la GPU piena", "Działaj nawet przy pełnym GPU",
     "Ook draaien als de GPU vol is", "Работать даже при загруженной видеокарте"},
    // S_FORCE_SUB
    {"Never pause or slow down, even in heavy games", "Ağır oyunlarda bile durdurma, yavaşlatma",
     "Nie pausieren oder drosseln, auch in schweren Spielen", "Nunca pausar ni reducir, incluso en juegos pesados",
     "Jamais de pause ni de réduction, même dans les jeux lourds", "Nunca pausar nem reduzir, mesmo em jogos pesados",
     "Mai mettere in pausa o ridurre, anche nei giochi pesanti", "Bez pauz i ograniczeń, nawet w ciężkich grach",
     "Nooit pauzeren of afremmen, ook in zware games", "Не останавливаться и не упрощать даже в тяжёлых играх"},
    // S_UPD_TITLE
    {"Version %s is ready", "%s sürümü hazır", "Version %s ist verfügbar", "La versión %s está disponible", "La version %s est disponible", "A versão %s está disponível", "La versione %s è disponibile", "Wersja %s jest dostępna", "Versie %s is beschikbaar", "Доступна версия %s"},
    // S_UPD_BODY
    {"FrameDuplicate downloads it, closes and opens again. Your settings stay.", "FrameDuplicate onu indirir, kapanır ve yeniden açılır. Ayarların kalır.", "FrameDuplicate lädt sie herunter, schließt sich und öffnet sich neu. Deine Einstellungen bleiben.", "FrameDuplicate la descarga, se cierra y se abre de nuevo. Tus ajustes se conservan.", "FrameDuplicate la télécharge, se ferme et se rouvre. Vos réglages sont conservés.", "O FrameDuplicate baixa, fecha e abre de novo. Suas configurações ficam.", "FrameDuplicate la scarica, si chiude e si riapre. Le impostazioni restano.", "FrameDuplicate pobierze ją, zamknie się i otworzy ponownie. Ustawienia zostaną.", "FrameDuplicate downloadt hem, sluit en opent opnieuw. Je instellingen blijven.", "FrameDuplicate скачает её, закроется и откроется снова. Настройки сохранятся."},
    // S_UPD_BUTTON
    {"Update now", "Şimdi güncelle", "Jetzt aktualisieren", "Actualizar ahora", "Mettre à jour", "Atualizar agora", "Aggiorna ora", "Aktualizuj teraz", "Nu bijwerken", "Обновить"},
    // S_UPD_LOADING
    {"Downloading… %d%%", "İndiriliyor… %%%d", "Wird geladen… %d%%", "Descargando… %d%%", "Téléchargement… %d%%", "Baixando… %d%%", "Download in corso… %d%%", "Pobieranie… %d%%", "Downloaden… %d%%", "Загрузка… %d%%"},
    // S_UPD_CHECK
    {"Check for updates", "Güncellemeleri denetle", "Nach Updates suchen", "Buscar actualizaciones", "Rechercher des mises à jour", "Procurar atualizações", "Cerca aggiornamenti", "Sprawdź aktualizacje", "Zoeken naar updates", "Проверить обновления"},
    // S_UPD_CHECKING
    {"Checking…", "Denetleniyor…", "Wird gesucht…", "Buscando…", "Recherche…", "Procurando…", "Ricerca…", "Sprawdzanie…", "Zoeken…", "Проверка…"},
    // S_UPD_CURRENT
    {"You have the newest version", "En yeni sürümü kullanıyorsun", "Du hast die neueste Version", "Tienes la versión más reciente", "Vous avez la dernière version", "Você tem a versão mais recente", "Hai la versione più recente", "Masz najnowszą wersję", "Je hebt de nieuwste versie", "У вас последняя версия"},
    // S_UPD_FAILED
    {"The update did not work. You can download it from the website.", "Güncelleme olmadı. Siteden indirebilirsin.", "Das Update hat nicht geklappt. Du kannst es von der Website laden.", "La actualización falló. Puedes descargarla de la web.", "La mise à jour a échoué. Vous pouvez la télécharger sur le site.", "A atualização falhou. Você pode baixá-la no site.", "L'aggiornamento non è riuscito. Puoi scaricarlo dal sito.", "Aktualizacja się nie udała. Możesz ją pobrać ze strony.", "De update is niet gelukt. Je kunt hem van de website downloaden.", "Не удалось обновить. Скачайте версию с сайта."},
    // S_UPD_PAGE
    {"Open website", "Siteyi aç", "Website öffnen", "Abrir la web", "Ouvrir le site", "Abrir o site", "Apri il sito", "Otwórz stronę", "Website openen", "Открыть сайт"},
    // S_UPD_DONE
    {"Updated to version %s.", "%s sürümüne güncellendi.", "Auf Version %s aktualisiert.", "Actualizado a la versión %s.", "Mis à jour vers la version %s.", "Atualizado para a versão %s.", "Aggiornato alla versione %s.", "Zaktualizowano do wersji %s.", "Bijgewerkt naar versie %s.", "Обновлено до версии %s."},
    // S_TAB_GEN
    {"Frame Generation", "Kare Üretimi", "Bilder erzeugen", "Generar fotogramas", "Images générées", "Gerar quadros", "Genera fotogrammi", "Generowanie klatek", "Frames maken", "Генерация кадров"},
    // S_TAB_PIC
    {"Picture", "Görüntü", "Bild", "Imagen", "Image", "Imagem", "Immagine", "Obraz", "Beeld", "Картинка"},
    // S_PIC_TITLE
    {"Picture Enhancement", "Görüntü İyileştirme", "Bildverbesserung", "Mejora de imagen", "Image améliorée", "Melhoria de imagem", "Migliora immagine", "Lepszy obraz", "Beeldverbetering", "Улучшение картинки"},
    // S_PIC_SUBTITLE
    {"Sharper and clearer, in every game.", "Her oyunda daha net ve canlı.", "Schärfer und klarer, in jedem Spiel.", "Más nítido y claro, en todos los juegos.", "Plus net et plus clair, dans tous les jeux.", "Mais nítido e claro, em todos os jogos.", "Più nitido e chiaro, in ogni gioco.", "Ostrzej i wyraźniej, w każdej grze.", "Scherper en helderder, in elke game.", "Чётче и ярче в любой игре."},
    // S_PIC_STYLE
    {"STYLE", "GÖRÜNÜM", "STIL", "ESTILO", "STYLE", "ESTILO", "STILE", "STYL", "STIJL", "СТИЛЬ"},
    // S_PIC_ADJUST
    {"FINE TUNING", "İNCE AYAR", "FEINEINSTELLUNG", "AJUSTE FINO", "RÉGLAGE FIN", "AJUSTE FINO", "REGOLAZIONE", "DOKŁADNE USTAWIENIA", "FIJNAFSTELLING", "ТОЧНАЯ НАСТРОЙКА"},
    // S_OFF
    {"Off", "Kapalı", "Aus", "Apagado", "Arrêt", "Desligado", "Spento", "Wył.", "Uit", "Выкл."},
    // S_PRE_SHARP
    {"Sharp", "Net", "Scharf", "Nítido", "Net", "Nítido", "Nitido", "Ostry", "Scherp", "Чётко"},
    // S_PRE_VIVID
    {"Vivid", "Canlı", "Lebendig", "Vivo", "Éclatant", "Vivo", "Vivace", "Żywy", "Levendig", "Ярко"},
    // S_PRE_DARK
    {"Dark scenes", "Karanlık sahne", "Dunkle Szenen", "Escenas oscuras", "Scènes sombres", "Cenas escuras", "Scene scure", "Ciemne sceny", "Donkere scènes", "Тёмные сцены"},
    // S_PRE_CUSTOM
    {"Custom", "Özel", "Eigene", "Personalizado", "Personnalisé", "Personalizado", "Personalizzato", "Własny", "Aangepast", "Своё"},
    // S_SL_SHARP
    {"Sharpening", "Netleştirme", "Schärfen", "Nitidez", "Netteté", "Nitidez", "Nitidezza", "Wyostrzanie", "Verscherpen", "Резкость"},
    // S_SL_VIB
    {"Vibrance", "Canlılık", "Farbkraft", "Intensidad", "Vibrance", "Vivacidade", "Vividezza", "Żywość kolorów", "Levendigheid", "Сочность"},
    // S_SL_CON
    {"Contrast", "Kontrast", "Kontrast", "Contraste", "Contraste", "Contraste", "Contrasto", "Kontrast", "Contrast", "Контраст"},
    // S_SL_DARK
    {"Brighten dark areas", "Karanlığı aydınlat", "Dunkles aufhellen", "Aclarar zonas oscuras", "Éclaircir les zones sombres", "Clarear áreas escuras", "Schiarisci le zone scure", "Rozjaśnij ciemne miejsca", "Donkere delen lichter", "Осветлить тёмное"},
    // S_PIC_HINT
    {"Works while the game runs: every change shows at once.", "Oyun çalışırken de olur: her değişiklik hemen görünür.", "Geht auch im laufenden Spiel: Jede Änderung ist sofort zu sehen.", "Funciona con el juego en marcha: cada cambio se ve al instante.", "Marche pendant le jeu : chaque changement se voit aussitôt.", "Funciona com o jogo aberto: cada mudança aparece na hora.", "Funziona anche durante il gioco: ogni modifica si vede subito.", "Działa podczas gry: każdą zmianę widać od razu.", "Werkt terwijl de game draait: elke wijziging is meteen te zien.", "Работает прямо во время игры: изменения видны сразу."},
    // S_HINT_OFF
    {"No extra frames. Only the picture settings are applied.", "Ek kare üretilmez. Yalnızca görüntü ayarları uygulanır.", "Keine zusätzlichen Bilder. Nur die Bildeinstellungen wirken.", "Sin fotogramas extra. Solo se aplican los ajustes de imagen.", "Aucune image en plus. Seuls les réglages d'image s'appliquent.", "Sem quadros extras. Só os ajustes de imagem são aplicados.", "Nessun fotogramma in più. Si applicano solo le impostazioni immagine.", "Bez dodatkowych klatek. Działają tylko ustawienia obrazu.", "Geen extra frames. Alleen de beeldinstellingen werken.", "Без дополнительных кадров. Работают только настройки картинки."},
};
}  // namespace

const char* T(Str s) {
    if (s < 0 || s >= S_COUNT) return "";
    const char* t = kText[s][g_lang];
    return t ? t : kText[s][0];
}
void SetLanguage(int index) { g_lang = (index >= 0 && index < kLanguageCount) ? index : 0; }
int Language() { return g_lang; }
const char* LanguageName(int index) { return (index >= 0 && index < kLanguageCount) ? kNames[index] : kNames[0]; }
const char* LanguageCode(int index) { return (index >= 0 && index < kLanguageCount) ? kCodes[index] : kCodes[0]; }
int LanguageFromCode(const char* code) {
    for (int i = 0; i < kLanguageCount; i++)
        if (code && !std::strcmp(code, kCodes[i])) return i;
    return 0;
}
