# Datenpfad und Validierung

## PC-Anwendung

1. `src/app/main.cpp` verwaltet die Qt-Oberfläche und validiert die Frequenzeingabe. Jede Konfigurationsänderung bekommt eine neue Revision. Veraltete Ergebnisse erreichen die Anzeige nicht.
2. Der Worker besitzt den UHD-Zugriff. `src/spectrum/plan.cpp` wählt Takt, Dezimation und Abstimmungen. Der native C++-Empfänger in src/device/fpga.cpp prüft das Image, LO-Lock und jedes Paket. Die C-Brücke bedient den Roh-IQ-Durchsatztest und die übrigen Instrumente.
3. Der FPGA berechnet 1024 Punkte und überträgt pro Bin die Spitzenleistung aus 8 oder 64 FFTs. Für REC, Audio und Trigger liefert er zusätzlich sc16. Der PC übernimmt Frequenzmaske, Kanalintegration, Detektoren und Persistenz. [Phase 3](phase3.md) beschreibt die Skalierung und den lokalen Einpunktabgleich.
4. `src/gui/display.cpp` zeichnet mit Qt und OpenGL oder einem CPU-Canvas. Die GUI übernimmt das neueste Spektrum aus einem begrenzten Zwischenspeicher. Bei langsamer Anzeige können Frames entfallen, auch wenn UHD keinen Verlust meldet. Der Wasserfall hat bis zu 30 Sekunden Verlauf. Der Max-Hold gilt für angezeigte Frames. Der Modus besitzt keine garantierte Echtzeitbandbreite.

Die Anordnung von Kanalzeile, Messfenster, Diagrammfuß und Funktionstasten orientiert sich am [FSW-Handbuch, S. 46 und 84](https://assets.rohde-schwarz.com/download/manuals/downloads/200_209747_1/FSW_UserManual_en_58.pdf#page=84).

## Fortlaufender und einzelner Sweep

Pro Abstimmung fordert die App zwei Spektrumpakete an und verwirft das erste. Sie übernimmt bis zu 392 Bins aus einem Seitenband mit Abstand zu DC und Filterkante. Während des ersten Durchlaufs bleiben unbemessene Bereiche leer. Anschließend ersetzt jeder abgeschlossene Durchlauf die vorige Kurve. Der Wasserfall übernimmt nur vollständige Sweeps. Im Einzelbetrieb endet die Messung nach einem Durchlauf. Der Sweep kann Ereignisse zwischen Abstimmungen verpassen.

## Reproduzierbare Tests

`build.cmd` prüft FFT-Pegel, Frequenzvorzeichen, Fenster, Sweep-Abdeckung, simulierten Empfang, Kanalwechsel, Aufnahmelänge und GUI-Darstellung. Die NumPy-Prüfung vergleicht alle 4096 Leistungswerte eines komplexen Testsignals. In PowerShell im Projektordner testet die folgende Sequenz explizit mit Hardware.

```powershell
$env:PATH = "$HOME\radioconda\Library\bin;$env:PATH"
$env:UHD_IMAGES_DIR = (Resolve-Path .local\reference\B220-Images).Path
.\build\receiver_test.exe --hardware
.\tools\benchmark.ps1
.\tools\benchmark.ps1 -Long
```

Der Integrationstest fordert 250 Live-Frames an, speichert temporär 500000 komplexe Samples auf RX0, prüft die Dateigröße, misst Full Span und wechselt zurück zur Live-Ansicht. Das temporäre Verzeichnis wird beim Beenden entfernt. Die getrennten UHD-Benchmarks schreiben Logs unter `.local/`. Bei Überläufen die Rate reduzieren. Vor Freigabe längere Läufe unter definierter Hostlast sowie physisches Abziehen und Wiederanstecken prüfen.

Im Phase-1-Test vom 29.12.2026 erreichten 250 Live-Frames 7,99429 MS/s und 1951,73 FFT/s. UHD meldete keine Überläufe, die Zeitstempelprüfung keine verlorenen Samples. Die Aufnahme auf Kanal 1 enthielt 500000 endliche, veränderliche IQ-Paare (4000000 Byte). Der Sweep benötigte 12,37 s für 927 Schritte. Nach der Rückkehr zu Kanal 0 ergaben sich 7,9952 MS/s. Der maximale absolute Fehler der normierten Binleistung gegenüber NumPy lag im separaten Signalgenerator-Test bei 2,13 × 10⁻⁸. Die Markerprüfung testet Peak-Suche, manuelle Wahl, M2, leere Sweep-Bereiche und das Zurücksetzen ohne Hardware.

Die USB-Dialogprüfung mit Hardware lässt sich mit den oben gesetzten Pfaden und `$env:QT_PLUGIN_PATH="$HOME\radioconda\Library\lib\qt6\plugins"` starten. `$env:QT_QPA_PLATFORM='offscreen'` hält den automatisierten Test im Hintergrund. `.\build\usb_test.exe --hardware --all --sc8 --confirm` prüft alle 8-Bit-Stufen und die längere Bestätigung. Ohne `--sc8` gilt bei `--all` das 16-Bit-Autoprofil. Für die spätere interaktive Nutzung ein neues Terminal öffnen.

## Testkriterien der Anwendung

`src/gui/usb.cpp` misst mit dem regulären Worker die Übertragung von Roh-IQ. Jede Rate hat eigene Zeit- und Verlustzähler. Die Sollrate muss mit dem UHD-Rückgabewert bis auf 1 Hz übereinstimmen. Die Messzeit läuft ab Streamstart. Nur vollständige Blöcke zählen. Die IQ-Nutzdatenrate ergibt sich aus der Anzahl verarbeiteter Samples mal 2 oder 4 Byte geteilt durch die verstrichene Zeit. FPGA-interne Daten und USB-Header bleiben unberücksichtigt.

`src/spectrum/rates.h` akzeptiert ausschließlich echte RX-Läufe mit voller Dauer, ohne UHD-Fehler, Überlauf, Zeitstempelsprung oder fehlende Samples und mit mindestens 99 % der Sollrate im Zeitmittel. Die 1-%-Toleranz betrifft die Zeitmessung. Für erkannte Sampleverluste gilt null Toleranz. Ergebnisse werden innerhalb eines Transportprofils verglichen. Schlägt die lange Bestätigung fehl, prüft die Anwendung niedrigere erfolgreiche Kandidaten absteigend. Logs und CSV unterscheiden sich von den separaten UHD-Benchmarks ohne FFT.

## Bandbreitenbudget

Rechenbeispiele ohne USB- und CHDR-Header. [Hardwaremessungen](board-fft.md) sind getrennt dokumentiert.

| Modus | Annahme | Nutzlast |
|---|---|---:|
| Live-Spektrum und Wasserfall | 8 MS/s, Peak ×64 | 1,003 MB/s |
| Raw-IQ-Datei | 1 × 8 MS/s fc32 | 64 MB/s Datenträger |
| Sweep | 485 × 2 VRF1-Pakete | 7,97 MB pro Durchlauf |
| FPGA-Spektrum VRF1 | 8 MS/s, Peak über 8 × 1024, inkl. VRF1-Kopf | 8,023 MB/s |
| REC / Demod | 8 MS/s sc16 und VRF1 Peak ×8 | 40,023 MB/s |
| [VNA mit externer Quelle](phase4.md) | 2 × 2 MS/s sc16 während der Aufnahme | 16 MB/s |
| Protokollanalyse | 20 MS/s sc8 oder 1000 Frames/s à 256 Byte | 40 MB/s oder 0,256 MB/s |

Die zeitliche Spitzenwertbildung im [FPGA-Entwurf](phase2.md) reduziert die Nutzlast. Dabei entfallen Phase und zeitliche Zuordnung innerhalb der Gruppe. Für Detailanalysen und Aufnahmen bleibt der IQ-Pfad erhalten.
