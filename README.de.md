# Wii Mini WLAN-Stick

*English: [README.md](README.md)*

Ein kleiner **Raspberry Pi Zero W** (oder Zero 2 W, oder Orange Pi Zero 2W), der sich als USB-Stick einer **Wii Mini** ausgibt. Homebrew-Programme und Dateien kommen über WLAN drauf, und der Stick wird **direkt an der Wii** zwischen PC und Wii umgeschaltet, mit zwei kleinen Homebrew-Programmen. Umstecken muss man nichts.

![Beispiele der Designs](themes/preview.png)

Dazu kommt das **Wii-Cockpit**: eine 3D-Startseite mit Live-Daten vom Pi. Die Wii Mini kann direkt dort hinein starten.

![Wii-Cockpit: Englisch und Deutsch](docs/cockpit.png)

> **Nutzung auf eigene Gefahr.** Änderungen an der Software einer Konsole können sie dauerhaft unbrauchbar machen („Brick“). Keine Gewährleistung, keine Haftung, siehe [Haftungsausschluss](#haftungsausschluss).

## Was es kann

- Der Pi ist für die Wii ein USB-Speicher (FAT32, USB-Gadget-Modus).
- Es hat immer nur eine Seite Zugriff. Gleichzeitiger Zugriff würde das Dateisystem zerstören.
- **Stick an PC** im Homebrew Channel gibt den Speicher an eine Netzwerkfreigabe.
- **Stick an Wii** holt ihn zurück. Solange der PC den Speicher hat, sieht die Wii einen winzigen Ersatz-Stick, auf dem nur dieses Programm und „Alles aus“ liegen.
- Kopiert der PC noch, wartet die Wii. HOME bricht ab.
- **Alles aus** fährt den Pi sauber herunter, danach schaltet sich die Wii selbst aus.
- Fernbedienung fürs Handy im Browser unter `http://wiistick.local` (nur im Heimnetz, ohne Passwort): umschalten und Pi ausschalten.
- Das **Wii-Cockpit** fasst die einzelnen Programme in einer 3D-Oberfläche zusammen (siehe unten).
- Nach jedem Start gehört der Stick der Wii.
- Auf einer aufgeteilten Karte verträgt der Pi es, wenn die Wii einfach ausgeschaltet wird.
- 20 selbst gezeichnete Designs für WiiFlow Lite sind dabei.

## Das Wii-Cockpit

Vier Seiten: Cockpit (Wii-Menü, Homebrew Channel, Sprache, Alles aus), Spiele, Klassiker und Tools (Stick an PC und alles Übrige). Es spricht Deutsch und Englisch und richtet sich nach der Wii, die Weltkugel auf der Seite Cockpit stellt es von Hand um. Programme aus `/apps` findet es selbst. Uhr, CPU, RAM, freier Platz, WLAN und Temperatur kommen etwa jede Sekunde live vom Pi.

| Taste | Funktion |
|---|---|
| Steuerkreuz links / rechts | Programm wählen, am Ende geht es auf der nächsten Seite weiter |
| A, oder Zeigen + A | starten |
| Minus / Plus, oder Steuerkreuz hoch / runter | Seite wechseln |
| 1 | Hintergrund: Seidenband, Punkte, Lavalampe |
| 1 (halten) | Lounge |
| 2 | Wii-Menü |
| HOME | Homebrew Channel |
| B (halten) + 1 | Priiloader |
| Power | Pi und Wii ausschalten |

**Lounge und Bildschirmschoner:** In der Lounge verschwinden die Menüs, nur der Hintergrund bleibt. Sechs Themen (Lavalampe, Seifenblasen, Sternenflug, Polarlicht, Seidenband, Punktemeer), dazu Farben, Tempo, Anzahl und Transparenz. HOME zeigt die Tasten, B führt zurück. Mit gehaltenem A treiben die Blasen zum Zeiger. Die Hinweise blenden sich von selbst aus, die Einstellungen bleiben gespeichert. Nach 5 Minuten ohne Eingabe startet die Lounge als Bildschirmschoner.

![Themen der Lounge](docs/lounge.png)

**Direkt ins Cockpit starten** geht nur, wenn [Priiloader](https://github.com/DacoTaco/priiloader) schon installiert ist (getestet mit 0.10.0). Bitte nur einrichten, wenn der Rückweg bekannt ist:

1. Im Cockpit B halten und 1 drücken. In Priiloader Load/Install File wählen, 10 Sekunden warten, Wii-Cockpit auswählen und A drücken, bis „installed“ erscheint.
2. Zur Probe einmal „Installed File“ starten.
3. Settings: `Autoboot: Installed File`, `Return to: Autoboot`, dann save settings.

Rückweg: USB-Tastatur anstecken und beim Einschalten immer wieder ESC drücken. So öffnet sich Priiloader, dort Autoboot auf System Menu stellen.

Bleibt es bei Schritt 1 schwarz: Pi herunterfahren (Handy-Fernbedienung), Wii aus, Netzteil 10 Sekunden ziehen, noch einmal versuchen. Das kam hier einmal vor, der zweite Versuch klappte.

## So funktioniert das Umschalten

Das Wii-Programm schreibt seinen Wunsch als ein Byte in Sektor 64, das ist ungenutzter Platz vor der ersten Partition. Ein Dienst auf dem Pi liest diesen Sektor, wartet, bis die Konsole wieder im Wii-Menü ist, und schaltet dann um. Das Wii-Programm schreibt nur, wenn dort schon die Kennung des Pi steht. Andere USB-Geräte werden also nie beschrieben.

Das Cockpit nutzt drei weitere Sektoren: Der Pi schreibt seine Live-Daten in Sektor 65, die Wii ein Lebenszeichen in Sektor 66 und die Einstellungen der Lounge in Sektor 67. Der Pi schreibt nur, solange das Cockpit läuft, das schont die Speicherkarte. Das Bild rechnet die Wii selbst.

Wii-Menü und Homebrew unterscheidet der Pi an der USB-Geschwindigkeit: Full Speed im Wii-Menü, High Speed in Homebrew und Spielen. So beobachtet an einer Wii Mini.

## Was man braucht

- Eine Wii Mini, auf der der Homebrew Channel schon installiert ist, siehe [Zuerst der Homebrew Channel](#zuerst-der-homebrew-channel)
- microSD-Karte ab 16 GB und ein USB-**Datenkabel**
- Einen dieser kleinen Rechner:

| Gerät | Für wen | Stand |
|---|---|---|
| **Raspberry Pi Zero W** | **Empfehlung:** günstig, reicht völlig, startet etwas langsamer | getestet, genau nach dieser Anleitung |
| **Raspberry Pi Zero 2 W** | gleiche Installation, vier Kerne, meist teurer | noch nicht getestet, Rückmeldungen willkommen |
| **Orange Pi Zero 2W** | startet schnell, sein WLAN ist aber empfindlicher, siehe [eigener Abschnitt](#orange-pi-zero-2w) | läuft im Alltag, dort aber mit einer von Hand gebauten Karte |

Beim Pi Zero W kamen an der Wii gleichmäßig rund 8 MB/s an.

Der Pi Zero **ohne W** hat kein WLAN und passt nicht. Der Pi hängt über seine Daten-Buchse an der Wii (beim Raspberry die mit „USB“ beschriftete) und bekommt darüber auch Strom.

### Zuerst der Homebrew Channel

Dieses Projekt verändert die Konsole nicht, es braucht eine, auf der Homebrew schon läuft. Bei der Wii Mini geht das mit **[BlueBomb](https://github.com/Fullmetal5/bluebomb)**, über Bluetooth. Dafür braucht man einen Rechner mit Linux, einen Bluetooth-Adapter und einen gewöhnlichen USB-Stick (FAT32).

1. Der [BlueBomb-Anleitung](https://wii.hacks.guide/bluebomb) auf wii.hacks.guide Schritt für Schritt folgen (Englisch). Immer die Schritte für die **Wii Mini** nehmen, nicht die der normalen Wii, und lieber keine Videos.
2. Gleich danach ein **NAND-Backup** machen und gut aufheben.
3. Freiwillig: [Priiloader](https://wii.hacks.guide/priiloader), nur nötig für den Direktstart ins Cockpit.

Ein Fehler dabei kann die Konsole unbrauchbar machen. Die Werkzeuge stammen aus eigenen Projekten und sind hier nicht enthalten.

## Installation (Raspberry Pi)

**1. Karte beschreiben.** Im [Raspberry Pi Imager](https://www.raspberrypi.com/software/) **Raspberry Pi OS Lite (32-bit)** wählen, die normale Fassung, nicht „Legacy“. In den Anpassungen Rechnername `wiistick`, Benutzer, Passwort, WLAN und SSH einstellen. Der Pi Zero W und Zero 2 W kennen nur 2,4 GHz.

**2. Ein Wort löschen, noch vor dem ersten Start.** Karte neu einstecken und `windows/Karte vorbereiten.cmd` doppelklicken. Das klappt auch, wenn Windows dem Laufwerk `bootfs` keinen Buchstaben gibt. Fragen zum Formatieren immer abbrechen. Oder von Hand: auf dem Laufwerk `bootfs` in `cmdline.txt` das Wort `resize` entfernen, alles bleibt in einer Zeile. Sonst breitet sich das System beim ersten Start über die ganze Karte aus, und für die Wii bleibt kein eigener Bereich.

**3. Pi starten und einrichten.** Den Pi zuerst an ein USB-Netzteil hängen, ein paar Minuten warten, dann am PC im Ordner dieses Projekts:

```bash
scp -r pi BENUTZER@wiistick.local:umschalter
ssh BENUTZER@wiistick.local
```

Und auf dem Pi:

```bash
sudo bash umschalter/wii-stick.sh setup
sudo reboot
```

Unterwegs fragt er nach einem Passwort für die Netzwerkfreigabe. Am Ende steht `SETUP-OK`. Danach kommt der Pi an die Wii, im Homebrew Channel erscheinen Wii-Cockpit, Stick an PC und Alles aus.

**Ohne Aufteilung und Schutz**, zum Beispiel auf einer schon benutzten Karte: `setup --einfach`. Der Wii-Speicher ist dann eine große Datei, und der Pi muss immer über „Alles aus“ ausgeschaltet werden. Danach mit der Wii im Wii-Menü die Programme aufspielen:

```bash
sudo wii-stick pc
mkdir -p /srv/wii/apps
cp -r ~/umschalter/an-pc /srv/wii/apps/stick_an_pc
cp -r ~/umschalter/alles-aus /srv/wii/apps/alles_aus
cp -r ~/umschalter/cockpit /srv/wii/apps/cockpit
sudo wii-stick wii
```

## Aufgeteilte Karte und Schutz

Das System bekommt die ersten 6 GB, der Rest gehört der Wii. Das bringt zwei Dinge:

- **Schutz beim Ausschalten:** Das System läuft schreibgeschützt, Änderungen landen nur im Arbeitsspeicher. Die Wii darf man deshalb einfach ausschalten. Ausnahme: nicht, während etwas auf den Stick kopiert wird oder ein Spiel speichert, denn der Wii-Bereich bleibt beschreibbar.
- **Neu aufspielen, ohne den Wii-Bereich zu verlieren:** Installation wiederholen, `setup` erkennt den vorhandenen Bereich und lässt ihn unverändert. **Schritt 2 ist dabei entscheidend:** Wer das Wort `resize` vergisst, verliert den Wii-Bereich. Wichtiges vorher sichern.

Weil Änderungen am System nach dem Ausschalten weg sind, für Updates, neues WLAN oder ein neues Passwort so vorgehen:

```bash
sudo wii-stick schutz aus && sudo reboot
# ... ändern ...
sudo wii-stick schutz an && sudo reboot
sudo wii-stick schutz status
```

**Neue Fassung dieses Projekts einspielen:** Schutz aus und neu starten, den Ordner `pi` wieder nach `umschalter` kopieren, `setup` noch einmal ausführen, neu starten. Der Wii-Bereich bleibt dabei unverändert, neue Programme für die Wii kopiert man selbst nach `apps`.

Wird `wiistick.local` einmal nicht gefunden: kurz warten oder die Adresse aus dem Router benutzen.

Kommt man nicht mehr auf den Raspberry: am PC eine leere Datei `kein-schutz.txt` auf das Laufwerk `bootfs` legen, dann startet er normal.

## Dateien kopieren

Die Freigabe heißt `\\wiistick.local\wii`. Es gibt sie nur, solange der PC den Stick hat.

Dateien über etwa 300 MB besser mit `scp -r "F:\Mein Ordner" BENUTZER@wiistick.local:/srv/wii/` kopieren, das ist bei Windows 10 und 11 normalerweise dabei. Wahlweise geht WinSCP. Der Windows-Explorer lässt den Pi erst die volle Dateigröße reservieren, das dauert auf FAT32 Minuten, und er gibt vorher auf. Mit dem Pi Zero W sind 1 bis 1,3 MB/s zu erwarten.

In `windows` liegen Doppelklick-Dateien zum Umschalten vom PC. Dort zuerst den eigenen Pi-Benutzernamen eintragen. Sie erwarten einen SSH-Schlüssel unter `%USERPROFILE%\.ssh\wiistick_ed25519`.

Für die Designs den Inhalt von `themes` (ohne `preview.png`) nach `wiiflow/themes_lite` kopieren.

## Orange Pi Zero 2W

Gleiches Programm, etwas mehr Handarbeit. Grundlage ist das offizielle **Debian-12-Image (Bookworm, Server, Kernel 6.1)** von [orangepi.org](http://www.orangepi.org/). Das Vergrößern schaltet man hier an einem Linux-Rechner ab, bevor die Karte beschrieben wird:

```bash
xz -dk Orangepizero2w_*.img.xz 2>/dev/null || true      # nur falls noch gepackt
L=$(sudo losetup -fP --show Orangepizero2w_*.img)
sudo mount "${L}p1" /mnt
sudo touch /mnt/root/.no_rootfs_resize                   # Karte nicht vergrößern
sudo umount /mnt; sudo losetup -d "$L"
```

Danach die Karte beschreiben, mit Bildschirm und Tastatur oder über die serielle Konsole starten, mit `sudo orangepi-config` das WLAN einrichten, eigene Passwörter setzen, mit `sudo hostnamectl set-hostname wiistick` benennen und weiter mit Schritt 3.

- Zur Wii führt die **äußere** USB-C-Buchse, die mittlere bleibt leer.
- `setup` baut zusätzlich einen Wächter ein, der den WLAN-Treiber neu lädt, wenn er hängt, und schaltet Bluetooth ab, weil sich beide eine Antenne teilen.
- Kein `apt upgrade` ohne Sicherung, der Kernel des Herstellers ist empfindlich.
- Den Notausgang `kein-schutz.txt` gibt es hier nicht.

## Wii-Programme selbst bauen

Fertige Dateien liegen in `pi/an-pc`, `pi/an-wii`, `pi/alles-aus` und `pi/cockpit`. Selbst bauen:

```bash
docker run --rm -v "$PWD":/src devkitpro/devkitppc bash /src/wii/build.sh
```

## Stand

Getestet an **einer** Wii Mini (PAL) mit Pi Zero W und Raspberry Pi OS auf Basis von Debian 13: Umschalten in beide Richtungen, sauberes Ausschalten, Handy-Fernbedienung, Netzwerkfreigabe, das Cockpit samt Programmstart und Direktstart. Mit dem Pi Zero W sind die Spiele etwa 40 Sekunden nach dem Einschalten da, die Live-Daten nach etwa einer Minute. Nicht getestet: der Nunchuk in der Lounge, die englische Handy-Seite auf einem echten Handy, die Installation auf Zero 2 W und Orange Pi genau nach dieser Anleitung, der Docker-Befehl in dieser Form, andere Wii-Modelle, andere Pi-Modelle.

## Bitte beachten

- Nie Systemmenü, IOS oder cIOS der normalen Wii auf einer Wii Mini installieren.
- Die Handy-Seite hat kein Passwort. Jeder im eigenen Netz kann sie benutzen. Den Pi nie ins Internet freigeben.
- Die Wii nicht ausschalten, solange der PC kopiert oder ein Spiel speichert. Der Pi hängt an ihrem Strom.
- Das Projekt enthält keine Spiele, keine Cover, keine Schlüssel, keine Nintendo-Software und keine Werkzeuge zum Kopieren von Spielen, und es hilft auch nicht dabei. Es geht nur um eigene Dateien und Homebrew. Bitte das Recht im eigenen Land beachten.
- Keine Verbindung zu Nintendo, weder genehmigt noch unterstützt. Wii und Wii Mini sind Marken von Nintendo und stehen hier nur, um zu beschreiben, womit das Projekt läuft. Produktnamen in der Programmliste gehören ihren Inhabern.

## Haftungsausschluss

- **Keine Gewährleistung.** Das ist ein kostenloses Hobbyprojekt. Alles hier wird so bereitgestellt, wie es ist, ohne jede Gewährleistung. Es gelten die Abschnitte 15 bis 17 der [GPL-3.0](LICENSE).
- **Keine Haftung.** Soweit gesetzlich zulässig, haften die Urheber nicht für Schäden, die durch die Nutzung entstehen oder dadurch, dass etwas nicht funktioniert. Dazu gehören unbrauchbare oder beschädigte Konsolen, beschädigte Raspberry Pis, Speicherkarten oder andere Geräte, verlorene Daten und Spielstände und eine erloschene Herstellergarantie.
- **Eigene Verantwortung.** Jeder entscheidet selbst, was er mit seiner Konsole macht und welche Programme und Dateien er benutzt. Ob Änderungen an einer Konsole oder Sicherungskopien erlaubt sind, hängt vom Land ab. Bitte vorher informieren.
- **Keine illegale Nutzung.** Das Projekt ist nicht für Raubkopien oder andere illegale Zwecke gedacht, und die Urheber unterstützen das nicht. Bitte nicht nach Spielen, Schlüsseln oder Downloadquellen fragen, solche Anfragen werden nicht beantwortet.
- Das ist keine Rechtsberatung.

## Dankeschön

Dieses Projekt baut auf der Arbeit anderer auf. Wer Freude daran hat, spendiert ihnen einen Kaffee:

| Projekt | Was es hier macht | Unterstützen |
|---|---|---|
| [devkitPro](https://devkitpro.org) mit [libogc](https://github.com/devkitPro/libogc) | Compiler und Bibliotheken, ohne sie gäbe es kein Wii-Programm | [Patreon](https://www.patreon.com/devkitPro) |
| [BlueBomb](https://github.com/Fullmetal5/bluebomb) | öffnet der Wii Mini die Tür zu Homebrew | ein Stern auf GitHub |
| [Priiloader](https://github.com/DacoTaco/priiloader) | lässt die Wii direkt ins Cockpit starten | [Ko-fi](https://ko-fi.com/dacotaco) |
| [Homebrew Channel](https://github.com/fail0verflow/hbc) | startet Homebrew auf der Wii | ein Stern auf GitHub |
| [WiiFlow Lite](https://github.com/Fledge68/WiiFlow_Lite) | die Spielesammlung mit Covern | ein Stern auf GitHub |
| [Dolphin](https://dolphin-emu.org) | hier lief jede Fassung des Cockpits zuerst | Fehler melden, weitersagen |

## So ist es entstanden

Ein Mensch mit einer Wii Mini und vielen Ideen, dazu eine KI als Programmier-Buddy. Von fhu123 kommen die Ideen, die Hardware und die Tests an der echten Konsole, mit Fotos und Videos. [Claude](https://claude.com/claude-code) (Anthropic) hat die Programme für Pi und Wii geschrieben, sie im Emulator geprüft, Fehler gesucht und diese Anleitung verfasst.

> „Ohne deine Hilfe wäre ich da jetzt lange nicht. Ich hätte wochenlang recherchiert.“ (fhu123)

## Mitwirkende

Idee, Hardware und Tests an der Konsole: [fhu123](https://github.com/fhu123). Programmier-Buddy: Claude (Anthropic), mit Claude Code. Gebaut mit devkitPPC und libogc, die Lizenzen der benutzten Bausteine liegen in [licenses](licenses). Die Bilder vom Cockpit stammen aus dem Emulator Dolphin mit Beispielwerten. Die Designs haben eigens dafür geschriebene Skripte gezeichnet. Läuft mit Homebrew Channel, Priiloader und WiiFlow Lite, das sind eigene Projekte und hier nicht enthalten.

Lizenz: [GPL-3.0](LICENSE)
