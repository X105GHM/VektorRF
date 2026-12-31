# VectorRF bedienen

Diese Anleitung führt von der ersten Messung bis zur gespeicherten IQ-Aufnahme. Die abgebildeten Spektren und der USB-Test stammen vom B220 Mini. Die Abbildungen für ESP-NOW und VNA zeigen Daten aus dem separaten Testprogramm.

[Einrichtung](#build) · [Board](#geraet) · [Erste Messung](#start) · [Auflösung](#bandbreite) · [Marker und Verlauf](#marker) · [Trigger und REC](#aufnahme) · [Audio](#audio) · [Funkimpulse](#impulse) · [ESP-NOW](#protokoll) · [VNA](#vna) · [USB-Test](#usb) · [API](#api) · [Fehlersuche](#hilfe)

<a id="build"></a>
## 1. Bauen und ohne Board ausprobieren

Bei einer [heruntergeladenen Einzeldatei](portable.md#hardware) die Board-Dateien im Benutzerprofil einrichten und zur [ersten Messung](#start) springen. Die [Hinweise zu EXE und AppImage](portable.md) beschreiben Treiber, Start und Speicherorte.

### Windows x64

1. Visual Studio mit den C++-Werkzeugen für x64, CMake ab 3.24 und Ninja installieren. Das Build-Skript sucht Visual Studio über `vswhere`.
2. Qt ab 6.4 mit Widgets, OpenGLWidgets, Network und Concurrent sowie UHD, FFTW3f, Codec2, OpenSSL 3 und OpenCL samt Entwicklungsdateien bereitstellen. Auf dem Testrechner liegen sie unter `%USERPROFILE%\radioconda\Library`. Für ein anderes kompatibles Präfix in PowerShell etwa `$env:RADIO_LIB = 'D:\Radioconda\Library'` setzen.
3. Die zur UHD-Bibliothek passenden Boost-Header bereitstellen. Der getestete Aufbau verwendet Boost 1.86.0. CMake sucht auch unter `.local/boost/Library/include`. Dort muss dann `boost/version.hpp` liegen.
4. Im Projektordner die folgenden Befehle ausführen. Die letzten beiden Zeilen richten die Laufzeitpfade für das Testprogramm im aktuellen Terminal ein.

```powershell
.\build.cmd
if (!$env:RADIO_LIB) { $env:RADIO_LIB = "$HOME\radioconda\Library" }
$env:PATH = "$env:RADIO_LIB\bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$env:RADIO_LIB\lib\qt6\plugins"
```

Nach erfolgreichem CTest-Lauf startet `.\build\instrument_test.exe --simulate` die Testoberfläche. Nur dieses Programm erzeugt synthetische Messwerte. Für den normalen Betrieb unter Windows `.\VectorRF.cmd` verwenden. Das Skript setzt die Laufzeitpfade beim Start selbst.

### Linux x86-64

Die [Paketliste für Ubuntu](portable.md#linux) enthält auch ALSA und die Qt-Plattformplugins. Nach der Installation im Projektordner ausführen.

```bash
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j 6
ctest --test-dir build-linux --output-on-failure
./build-linux/instrument_test --simulate
```

Für grafische Tests eine laufende grafische Sitzung oder einen virtuellen X-Server verwenden. Unter Linux ersetzt `./build-linux/VectorRF` in den folgenden Beispielen den Windows-Starter. Für Hardwarezugriff vorher `export UHD_IMAGES_DIR="$PWD/.local/reference/B220-Images"` setzen. Der USB-Empfang auf nativer Linux-Hardware ist noch ungeprüft.

### Aufgezeichnete FPGA-Spektren öffnen

**VRF1 öffnen** oder **Strg+O** beendet die laufende Messung. Die Pfeiltasten wechseln zwischen Paketen. Die Achse zeigt den Abstand von der Mitte. Die Eingangsrate vor der Dezimation muss von Hand eingetragen werden, weil sie im Paket fehlt.

Die [VHDL-Simulation](phase2.md) erzeugt nach dem Windows-Build mit Vivado und NumPy eine passende Datei. Für diesen Datensatz **8 MS/s** wählen. Im ersten Paket liegt der Testton bei +570,3125 kHz und rund −6,02 dBFS.

```powershell
powershell.exe -NoProfile -File tools\fpga.ps1 -Task Sim
.\VectorRF.cmd --vrf build-fpga\verify\validated.vrf
```

<a id="geraet"></a>
## 2. B220 Mini einrichten

Der geprüfte Aufbau verwendet ein LibreSDR B220 Mini mit B210-Profil, internem Takt und USB 3. Der Profilname allein belegt keine kompatible FPGA-Pinbelegung. Vor dem ersten Betrieb [Board-Revision und Referenzdateien](audit.md) sowie den [geprüften Bitstream](board-fft.md#laden-und-wiederherstellen) vergleichen.

Bei einem eigenen Standard-Build gehören die folgenden Dateien in den lokalen Projektordner. Für den [öffentlichen Download](portable.md#hardware) gilt stattdessen der Ordner `hardware` im Benutzerprofil. Die Dateien sind im Quellpaket nicht enthalten.

```text
.local/
├── board-serial.txt
├── fpga/
│   └── vectorrf_reduced.bin
└── reference/
    └── B220-Images/
        ├── usrp_b200_fw.hex
        └── usrp_b210_fpga.bin
```

1. Die beiden gesicherten Originaldateien und den geprüften VectorRF-Bitstream bereitstellen. Mit `Get-FileHash .local\reference\B220-Images\*, .local\fpga\*.bin` die SHA-256-Werte mit den verlinkten Berichten vergleichen. Ein abweichender Eigenbau erfordert eine eigene Validierung.
2. Die Seriennummer des geprüften Boards als einzelne Zeile in `.local/board-serial.txt` eintragen. Zulässig sind 1 bis 40 ASCII-Buchstaben und Ziffern. Als ASCII oder UTF-8 ohne BOM speichern.
3. Den Build aus Abschnitt 1 einschließlich CMake-Konfiguration wiederholen. Beim eigenen Standard-Build wird die Seriennummer einkompiliert. Programme aus diesem Build enthalten sie ebenfalls. Ohne die Datei bleiben die Offline-Funktionen verfügbar.
4. Unter Windows den WinUSB-Treiber prüfen, unter Linux den USB-Zugriff des Benutzerkontos. Andere UHD-Anwendungen schließen. Den Empfänger direkt an einen USB-3-Port anschließen.

VectorRF prüft die Images vor dem Laden. Für das Spektrum lädt UHD die FPGA-Konfiguration flüchtig. USB-Test, Funkimpulse, Protokollanalyse und VNA verwenden die Referenzkonfiguration. Ein Moduswechsel kann daher einige Sekunden dauern. Flash und EEPROM bleiben unverändert.

<a id="start"></a>
## 3. Die erste Messung

```powershell
.\VectorRF.cmd --center 2440MHz --span 40MHz
```

![Live-Spektrum mit den Eingabefeldern für Center und Span rechts](images/spektrum.png)

**Orientierung im Fenster.** Rechts unter **F1 FREQ** stehen die Eingaben. Die blaue Zeile über dem Diagramm zeigt Start und Stop, der Diagrammfuß die tatsächlich verwendete Mitte, Punktzahl und Breite. Oben rechts kennzeichnet **LIVE** ein gleichzeitig erfasstes Frequenzfenster.

1. Mit **Strg+L** die Mitte auswählen, `2,44 GHz` eingeben und mit **Enter** bestätigen. Ohne Einheit gilt MHz. Eingaben wie `433920 kHz` sind ebenfalls möglich.
2. Den Span auf `40 MHz` stellen. Von der Mitte gehen je 20 MHz nach links und rechts. Die Achse reicht damit von 2420 bis 2460 MHz.
3. Den Mauszeiger über eine Spitze bewegen. Das Mausrad zoomt um diese Frequenz. Beim Umstimmen bleibt die vorige Kurve mit ihren bisherigen Achsen sichtbar, bis neue Daten vorliegen.
4. **Strg+P** hält an oder startet erneut. **F11** schaltet das Vollbild um. **Bild sichern** speichert die Ansicht als Bild.

**F3 AMPT → Pegel einpassen** verschiebt die Skala. **RF Gain** verändert dagegen die Verstärkung im Empfänger. Zum Vergleich zweier Messungen den Gain konstant lassen. Die Skala zeigt dBFS, also den Pegel relativ zur digitalen Vollaussteuerung. Für eine dBm-Schätzung des Messkanals ist ein [Abgleich mit bekannter Referenz](phase3.md#kanalleistung-und-abgleich) erforderlich.

### Einen größeren Bereich durchsuchen

![Sweep von 2400 bis 2480 MHz mit 4096 Punkten aus elf Abstimmungen](images/sweep.png)

Unter **F2 SPAN** Start und Stop eingeben und **Bereich übernehmen** drücken. Das Beispiel zeigt **80 MHz** in elf Abstimmungen. Oben steht die FFT-Länge einer Teilmessung, unten die Zahl der zusammengesetzten Messpunkte. Bei **SWEEP** können kurze Aussendungen zwischen zwei Abstimmungen fehlen.

**Einzeln** hält nach einem Durchlauf an. **Fortlaufend** aktualisiert das Diagramm und ergänzt je vollständigem Sweep eine Wasserfallzeile. **Full Span** durchsucht 70 MHz bis 6 GHz. Das ist auch der Startmodus ohne Parameter. Für einen kurzen Impuls zuerst den interessanten Bereich finden und anschließend den Span so weit reduzieren, bis **LIVE** angezeigt wird.

<a id="bandbreite"></a>
## 4. Auflösung und Bandränder wählen

![Menü F4 mit FFT-Fenster, Messpunkten, Bandbreiten und Randausgleich](images/bandbreite.png)

Unter **F4 BW** für den Anfang **Hann** und automatische Auflösung wählen. Die App passt Takt und Dezimation an. Bei 1024 sichtbaren Punkten beträgt der Abstand zweier Messpunkte `Span / 1024`. Die angezeigte RBW entspricht der äquivalenten Rauschbandbreite des Fensters.

| Span | Abstand der Messpunkte | RBW mit Hann |
| ---: | ---: | ---: |
| 40 MHz | 39,063 kHz | 58,594 kHz |
| 500 kHz | 488,28 Hz | 732,42 Hz |
| 200 kHz | 195,31 Hz | 292,97 Hz |

Unter etwa 4,883 kHz Span zeigt die App einen Ausschnitt. Der Abstand bleibt bei rund 4,77 Hz. Ein feineres RBW-Ziel oder 2048 bis 16 384 angeforderte Punkte können einen Sweep auslösen. Ein Stern an der RBW kennzeichnet ein unerreichtes Ziel. **VBW** glättet die Leistung zeitlich. Bei der Suche nach kurzen Signalen die Glättung zunächst ausschalten.

### Wenn der Pegel an den Rändern sinkt

- **Auto** korrigiert im Live-Betrieb die äußeren Punkte mit einem am Testgerät gemessenen Profil. Die maximale Anhebung steht unten im Diagramm.
- **Aus** zeigt die unveränderten FFT-Pegel. Für einen Vergleich denselben Träger einmal nahe der Mitte und einmal am Rand messen.
- **Schutzband** setzt bei mehr als 800 Punkten überlappende Teilmessungen zusammen. Damit liegen die verwendeten Punkte weiter innen. Das kostet Zeit. Für Trigger und IQ wieder **Live** wählen.

Der [Randausgleich](flatness.md) erfasst den relativen Verlauf des Rauschbodens. Für genaue Pegelvergleiche das Ergebnis mit einer bekannten Quelle prüfen.

<a id="marker"></a>
## 5. Spitzen vergleichen und zurückblättern

![Zwei Marker mit 20 MHz Frequenzabstand und 10,27 dB Pegeldifferenz](images/marker.png)

1. Mit der Maus über das Spektrum fahren. Die Anzeige liest Frequenz und Pegel an der waagerechten Position ab. Liegen mehrere Werte auf einem Pixel, erscheint die gezeichnete Spitze.
2. Links klicken, um **M1** festzusetzen. **F6 MKR → Peak Search** lässt ihn wieder der stärksten Spitze folgen.
3. Rechts auf einen zweiten Punkt klicken. **M2** zeigt die Differenz zu M1. Im Bild liegen die Marker 20 MHz auseinander. M2 liegt 10,27 dB höher. Erneut rechts auf denselben Punkt klicken entfernt M2.
4. Zum genaueren Betrachten **M1 → Center** drücken oder auf den gewünschten Punkt doppelklicken. Anschließend den Span verkleinern.

![Gelber Live-Trace, violetter Max Hold, blaue Persistenz und Wasserfall](images/spitzen.png)

Unter **F5 TRACE** lässt sich erkennen, ob eine Spitze dauerhaft oder nur gelegentlich auftritt.

| Einstellung | Was die Anzeige festhält |
| --- | --- |
| Clear / Write und Peak + | Den höchsten Wert jedes Frequenzpunkts im aktuellen Anzeigeintervall |
| Trace 2 Max Hold | Die höchsten angezeigten Werte seit dem Zurücksetzen als violette Kurve |
| Persistenz | Die Häufigkeit eines Pegels je Frequenzspalte. Seltene Treffer sind blau, häufige rot. |
| Wasserfall | Die zeitliche Abfolge der Spektren. Die jüngste Zeile steht oben. |

Mit dem Mausrad **im Wasserfall** bis zu 30 Sekunden zurückblättern. Der Cursor zeigt Frequenz, Pegel und Alter. Ein Klick springt zur neuesten Zeile. Nach einem Messneustart beginnt ein neuer Verlauf. **Trace zurücksetzen** vor einem Vergleich drücken, damit keine Spitzen aus dem vorherigen Durchlauf stehen bleiben.

### Messaufbau wiederverwenden

**SET** drücken und anschließend **P1** bis **P4** wählen. Zum Abrufen auf den Speicherplatz klicken oder **Strg+1** bis **Strg+4** verwenden. Beispielsweise P1 für 40 MHz Übersicht und P2 für denselben Bereich mit 500 kHz Span um eine einzelne Spitze belegen. Gain, Fenster, Bandbreiten, Anzeige und Triggermaske werden mitgespeichert. REC vorher beenden. Audio, Aufnahme und Trigger starten beim Abruf nicht von selbst.

<a id="aufnahme"></a>
## 6. Ein Ereignis auslösen und IQ speichern

Für Trigger, Audio und REC eine **Live-Messung mit höchstens 16 MHz Span** einstellen. Unter **F1 FREQ** die IQ-Rate zunächst auf **Auto** lassen. Wer eine bestimmte Rate für die spätere Auswertung braucht, kann 1, 2, 4, 8 oder 16 MS/s wählen. Sie muss den Span abdecken. Eine hohe fest eingestellte IQ-Rate kann die sichtbare Punktzahl bei kleinem Span reduzieren.

![F7 mit Kanalbreite, Triggerschwelle und je fünf Millisekunden Vor- und Nachlauf](images/trigger.png)

### Nur den kurzen Impuls erfassen

1. **F7 TRIG** öffnen. **Channel Offset** verschiebt die Maske relativ zur Mitte. **Channel Width** legt die Breite fest. Bei 0 kHz Offset und 500 kHz Breite umfasst die Maske ±250 kHz.
2. Den höchsten Hintergrundpegel **innerhalb** der Maske beobachten. Für ein Beispiel mit Rauschen bei −80 dBFS und Impulsen bei −50 dBFS zunächst −65 dBFS einstellen. Die im Bild sichtbaren −25 dBFS wären für dieses Beispiel zu hoch.
3. **Pretrigger** und **Posttrigger** zunächst auf je 5 ms setzen. **Einzeltrigger** drücken und erst nach gefülltem Vorlauf das Ereignis am eigenen Testgerät auslösen.
4. Sobald ein einzelner Frequenzpunkt die Schwelle erreicht, erfasst VectorRF die auslösende FFT-Gruppe samt Vor- und Nachlauf. Den Treffer mit **Trigger-IQ speichern** sichern, bevor ein neuer Trigger oder Quellenwechsel den Puffer ersetzt.

Löst der Trigger sofort aus, liegt häufig ein Dauerträger in der Maske. Den Bereich eingrenzen oder die Schwelle anheben. Für die Schwelle zählt der einzelne Frequenzpunkt. Der Kanalwert unter dem Diagramm summiert die Leistung mehrerer Punkte.

### Kurzaufnahme oder Daueraufnahme

**IQ sichern / 250 ms** startet eine neue Aufnahme von 250 ms und hält anschließend an. Für eine längere Messung oben **REC** drücken. Ein zweiter Klick beendet die Aufnahme. Der Tooltip zeigt den Speicherort im Dokumentenordner unter `VectorRF`.

Die Datei `.cf32` enthält abwechselnd I und Q als Little-Endian-Float32. Jedes Wertepaar belegt acht Byte. Die zugehörige `.cf32.json` einer REC-Aufnahme enthält Einstellungen, Zeitstempel, Anzahl der Samples und Fehlerstatus. Beide Dateien zusammen aufbewahren.

| IQ-Rate | Datenmenge pro Sekunde | Eine Minute |
| ---: | ---: | ---: |
| 2 MS/s | 16 MB | 960 MB |
| 8 MS/s | 64 MB | 3,84 GB |
| 16 MS/s | 128 MB | 7,68 GB |

Ein Tabwechsel oder eine Neuabstimmung beendet REC. Bei Lücken, zu langsamem Laufwerk oder weniger als 512 MiB freiem Speicher stoppt die Aufzeichnung. Bereits geschriebene Daten bleiben erhalten. Vor der Weiterverarbeitung den Fehlerstatus prüfen.

<a id="audio"></a>
## 7. Einen Kanal hören

```powershell
.\VectorRF.cmd --center 101MHz --span 500kHz --demod wfm
```

![FM breit mit 192 kHz Kanalfilter bei 101 MHz und aktiver Stummschaltung](images/demod.png)

Die Beispielmitte 101 MHz dient zum Einstellen des Empfängers. Welche Frequenz vor Ort belegt ist, zeigt das Spektrum.

1. Einen passenden Träger markieren und mit **M1 → Center** auf die Mitte legen. Für ein Seitenband dessen Trägerfrequenz einstellen.
2. Unter **F8 DEMOD** das zum Kanal passende Profil wählen. **FM breit** verwendet automatisch 192 kHz, **AM** 12 kHz, **USB** und **LSB** je 2,7 kHz. Die farbige Fläche markiert den Durchlassbereich.
3. Die Lautstärke niedrig einstellen. Der Start über `--demod` ist stummgeschaltet. **Stumm** lösen und die Rauschsperre zunächst öffnen. Die Ausgabe erfolgt mit 48 kHz mono.
4. Bei freiem Kanal die Schwelle erhöhen, bis das Rauschen verschwindet. Danach prüfen, ob leise Signale die Sperre noch öffnen. Der Sprachfilter begrenzt das Audio auf 300 Hz bis 3,4 kHz.
5. Sind Nachbarkanäle hörbar, den Kanalfilter etwas enger einstellen. Bei verzerrtem Ton oder fehlender digitaler Synchronisation zunächst wieder **Auto** wählen und die Mitte prüfen.

FreeDV nutzt Codec2. DMR, D-STAR, NXDN, P25, M17 und TETRA benötigen zusätzlich den geprüften lokalen DSD-neo-Decoder. Unterstützt wird der Empfang eines fest eingestellten, unverschlüsselten Sprachkanals. [Profile, Filterbreiten und Decoderinstallation](voice.md) beschreiben die einzelnen Modi.

<a id="impulse"></a>
## 8. Funkimpulse einer eigenen Fernbedienung

![Funkimpulse vor dem Start mit 433,92 MHz, 28 dB Gain und Auto-Schwelle](images/funkimpulse.png)

1. **Funkimpulse** öffnen oder `.\VectorRF.cmd --pulses` starten. Die Frequenz vom Gerät übernehmen. 433,92 MHz ist der voreingestellte Wert.
2. **Auto-Schwelle** aktiv lassen und **Trigger starten** drücken. Während der ersten 60 ms misst der Empfänger den Hintergrund. Erst bei **BEREIT** kurz die Taste betätigen.
3. Die erfassten Wiederholungen über die Auswahlliste vergleichen. Das Diagramm zeigt Millisekunden, die Tabelle einzelne Ein- und Ausschaltzeiten in Mikrosekunden.
4. Für eine Offline-Auswertung im Spektrum mit **2 MS/s** aufzeichnen und im Reiter **Funkimpulse** über **CF32 öffnen** laden.

Das Zeitraster beträgt 8 µs. Bei PWM werden Einschaltzeiten, bei PPM Pausen nach kurz und lang gruppiert. Ein Fragezeichen markiert eine unsichere Zuordnung. Hex fasst je vier vollständige Bits zusammen. Die [Profilvorschläge](reception.md) beruhen auf Pulsbreiten und Länge. Sie identifizieren das Gerät nicht eindeutig.

<a id="protokoll"></a>
## 9. ESP-NOW und WLAN untersuchen

![Simulierte ESP-NOW-Pakete und Beacons mit einer Temperaturkurve](images/protocol.png)

*Simulation aus dem Testprogramm. Die Tabelle enthält erzeugte Frames eines Laborsensors. Die Temperaturkurve zeigt, wie die Felddefinition auf die empfangenen Bytes angewendet wird.*

1. **ESP-NOW / WLAN** öffnen oder `.\VectorRF.cmd --protocol` ausführen. Für eigene Geräte den bekannten WLAN-Kanal 1 bis 13 einstellen und **Start** drücken. Der Empfänger verwendet 22 MS/s und 8 Bit pro Komponente bei 8176 Byte pro USB-Frame.
2. Die Fußzeile auf Empfangslücken prüfen. Live verarbeitet der Decoder 802.11b mit 1 Mbit/s und langer Präambel. Andere Übertragungsarten können im Spektrum sichtbar sein, ohne in der Paketliste zu erscheinen.
3. Über den Typfilter **ESP-NOW** wählen und die Liste mit der eigenen Senderadresse einschränken. Ein Paket anklicken. **Hex / ASCII** zeigt die Bytes. Bei fehlerhafter FCS bleiben die Nutzdaten leer.
4. Zum Auswerten einer Datei den Empfang stoppen und **Datei öffnen** wählen. Unterstützt sind klassisches PCAP mit 802.11 oder Radiotap sowie passende CF32-Daten mit 22 MS/s. Eine normale Spektrumaufnahme mit maximal 16 MS/s reicht dafür nicht aus.

### Einen eigenen Sensor darstellen

Sendet der Sensor zunächst eine vorzeichenbehaftete Temperatur in Hundertstelgrad und anschließend die Versorgungsspannung in Millivolt, unter **Decoder** diese Liste einfügen und **Übernehmen** drücken.

```json
[
  {"name":"Temperatur","type":"int16_t","offset":0,"endian":"little","scale":0.01,"unit":"°C"},
  {"name":"Spannung","type":"uint16_t","offset":2,"endian":"little","unit":"mV"}
]
```

Die Bytes `31 08 A5 0C` ergeben 20,97 °C und 3237 mV. Unter **Nutzdaten** die Temperatur auswählen. Bei unerwarteten Werten zuerst Bytefolge, Offset ab null und mögliche Füllbytes der Senderstruktur prüfen. **CSV** und **JSON** exportieren die gefilterte Auswahl.

Eine vorhandene LMK eines eigenen Peers ausschließlich unter **ESP-NOW / LMK** für die Sitzung eintragen. Mit **LMK entfernen** wieder löschen. Der Schlüssel und entschlüsselte Nutzdaten bleiben aus den Exporten heraus. Weitere Details stehen in der [Protokollanleitung](phase5.md).

<a id="vna"></a>
## 10. S21 mit zwei Empfangskanälen messen

![Simulierter S21-Verlauf mit Betrag und entfalteter Phase](images/vna.png)

*Simulation eines Zweitors. Der Marker zeigt bei 2437 MHz etwa −0,771 dB und −87,84°. Der simulierte Bereich ist 50 MHz breit. Der reale Zweikanalmodus erfasst 500 kHz gleichzeitig.*

**TX bleibt gesperrt.** Der reale Aufbau benötigt eine externe Quelle, einen Referenzabgriff und einen geeigneten leitungsgebundenen, gedämpften 50-Ω-Messaufbau. Vor dem Anschluss Buchsen und zulässige Eingangspegel am konkreten Board prüfen. Ohne diesen Aufbau lässt sich die Darstellung mit `.\build\instrument_test.exe --vna --simulate` ausprobieren.

1. Unter **VNA** den Zweikanalempfang wählen. RX0 erhält die Referenz, RX1 den Messzweig. Unter **Messung** die Mitte, Punktzahl, Mittelungen und Verstärkung festlegen.
2. **S21** und **Through / OSL** wählen. Die Messleitungen an der späteren Position des Prüflings direkt verbinden. Unter **Abgleich** den Durchgang mit **Through erfassen** speichern.
3. Die unveränderte Verbindung als Prüfling messen. Im gültigen Bereich sollten Betrag und Phase nahe 0 dB und 0° liegen. Bei ungültigen Punkten zuerst Referenzpegel und Kohärenz prüfen.
4. Den Prüfling einsetzen und **Prüfling messen** drücken. Mit dem Marker einzelne Punkte vergleichen. Bei Änderungen der Erfassungseinstellungen neu abgleichen.

Für Reflexion und umgekehrte Messrichtung ist zusätzliche externe Beschaltung nötig. Die [VNA-Dokumentation](phase4.md) beschreibt Standards, Referenzebenen und Export. Eine kalibrierte Messung an einem realen Prüfling steht noch aus.

<a id="usb"></a>
## 11. USB-Anschluss und Kabel vergleichen

![USB-Test mit Verlust bei 12 MS/s und bestandener Bestätigung bei 8 MS/s](images/usb.png)

*Ein einzelner Testlauf. Bei 12 MS/s trat nach 15,51 s ein Überlauf auf. 8 MS/s liefen 60,01 s mit 32 MB/s ohne gemeldeten Verlust. Die letzte Zeile ist die Bestätigungsmessung.*

1. **USB-Test** öffnen und zunächst **16 Bit / UHD Auto**, **10 s pro Stufe** und **Alle Raten** wählen. Die 60-Sekunden-Bestätigung aktiviert lassen.
2. **Test starten** drücken. Die App prüft 18 Stufen von 2 bis 61,44 MS/s. Ein Verlust beendet die jeweilige Stufe frühzeitig. Scheitert die Bestätigung, folgt die nächstniedrigere bestandene Rate.
3. Vor jedem Wechsel **CSV sichern**. Port, Kabel und Profil im Dateinamen festhalten. App schließen, genau eine Komponente wechseln und die Messung unter vergleichbarer Rechnerlast wiederholen.
4. Für einen direkten Vergleich **Nur gewählte Rate** einstellen. Das Profil **8 Bit / 8176 Byte** separat messen. Es halbiert das Datenvolumen auf USB und reduziert die Amplitudenauflösung.
5. **Übernehmen** speichert Profil und gewählte Test-Rate für dieses Board. **Schließen** verwirft Änderungen.

Der Test misst rohe IQ-Daten. Für das Spektrum kann der FPGA die Daten vor der Übertragung reduzieren. Deshalb lässt sich ein 40-MHz-Spektrum anzeigen, obwohl der Rechner im gezeigten Test nur 8 MS/s Roh-IQ dauerhaft übernommen hat.

<a id="api"></a>
## 12. Messwerte an andere Programme übergeben

Oben rechts **API · Lesen** wählen. Im Projektordner zunächst den Status und dann die stärksten Spitzen abfragen.

```powershell
python tools/vectorrf.py status
python tools/vectorrf.py peaks --limit 5
python tools/vectorrf.py peaks --watch 0.5
```

Die letzte Zeile schreibt alle 500 ms ein JSON-Ergebnis. **Strg+C** beendet die Abfrage. Für Messreihen `ready`, `sweep` und `run_id` prüfen, damit alte und neue Einstellungen getrennt bleiben.

**API · Steuern** gibt auch Start, Stopp und Einstellungen für lokale Programme desselben Benutzerkontos frei. Während einer Aufnahme oder eines scharfen Triggers bleibt die Steuerung gesperrt. **API · Aus** schließt die Verbindungen. [API-Befehle und MCP-Einrichtung](api.md) enthalten weitere Beispiele.

<a id="hilfe"></a>
## 13. Fehler eingrenzen

| Beobachtung | Nächster Schritt |
| --- | --- |
| „Kein Board konfiguriert“ | Beim Standard-Build `.local/board-serial.txt` prüfen und erneut bauen. Beim Download `hardware/board-serial.txt` im Benutzerprofil prüfen und neu starten. |
| „B220 Mini fehlt oder ist belegt“ | Andere Empfänger schließen. Board, Treiber und Seriennummer prüfen. Bei blockiertem Zugriff die App schließen und USB neu verbinden. |
| Ein Image fehlt oder weicht ab | Pfade und SHA-256 mit den [Referenzwerten](audit.md) und dem [FPGA-Bericht](board-fft.md#laden-und-wiederherstellen) vergleichen. |
| Nach dem Zoomen fehlt ein Signal | Die neuen Achsengrenzen prüfen. Für eine Gegenprobe **F2 → Digitaler Zoom** ausschalten und den Center leicht verschieben. [Messbeispiel 325 bis 360 MHz](board-fft.md#digitaler-zoom) |
| REC ist ausgegraut | Auf Live-Auflösung und höchstens 16 MHz Span wechseln. Einen laufenden Trigger beenden. |
| Ton fehlt | **Stumm**, Rauschsperre, Kanalmitte, Profil, Audioausgang und gegebenenfalls den lokalen Decoder prüfen. |
| Empfang stoppt bei Datenverlust | REC beenden, IQ-Rate reduzieren und den USB-Test wiederholen. Auf freien Speicherplatz achten. |
| Das Diagramm bleibt schwarz | Vor dem Start in PowerShell `$env:VECTORRF_CPU='1'` setzen. Damit zeichnet die CPU die Kurven. Die Spektrum-FFT bleibt auf dem FPGA. |

[Zurück zur Projektübersicht](../README.md)
