# FPGA-FFT auf dem B220 Mini

## Spektrum

`.\VectorRF.cmd --center 100MHz --span 10MHz` startet auf RX0 / RX2. Center, Span, Gain und Fenster lassen sich während der Messung ändern. Der bisherige Schalter `--fpga` ist ein Kürzel für die Ansicht mit 433,92 MHz und 8 MHz Span. Bei fehlendem Image, falscher Signatur oder Datenverlust stoppt die Messung.

**Auto** nutzt alle 1024 Punkte einer simultanen FFT, soweit die Hardware den Span abdeckt. Der [UHD-Mastertakt](https://files.ettus.com/manual/page_usrp_b200.html#b200_mcr) wird für diesen Aufbau zwischen 5 und 40 MHz eingestellt. Die DDC teilt durch eine Zweierpotenz bis 512, bei Bedarf halbiert ein weiterer FIR die Bandbreite. Für exakt passende Teiler bleibt der Takt erhalten. Ein Taktwechsel startet den Empfang mit neuer Zeitbasis. Der Empfänger prüft die vom Board zurückgegebenen Raten und die LO-Verriegelung.

| Span | Live-Punkte | Abstand | RBW Hann |
|---:|---:|---:|---:|
| 10 MHz | 1024 | 9765,625 Hz | 14 648,438 Hz |
| 200 kHz | 1024 | 195,313 Hz | 292,969 Hz |
| 5 kHz | 1024 | 4,883 Hz | 7,324 Hz |
| 1 kHz | 210 | 4,768 Hz | 7,153 Hz |

Unter 4882,8125 Hz zeigt die App einen auf ganze Binpaare gerundeten Ausschnitt. Die erreichbare Trennschärfe hängt auch von Fenster, Filterflanken und Taktstabilität ab. Unter 200 kS/s weist UHD auf die größere analoge Mindestfilterbreite hin. Die Selektivität entsteht hier digital. Für gedämpfte Randbins ist unter F4 der [Randausgleich](flatness.md) verfügbar.

**F4 BW** stellt das RBW-Ziel oder eine höhere Punktzahl ein. Die App setzt dazu bei Bedarf mehrere Teilmessungen zeitversetzt zusammen. Pro Abstimmung bleiben bis zu 392 Punkte eines Seitenbands. Acht Bins neben der Mitte und mindestens 112 Bins am Außenrand bleiben im Sweep frei. Die Frequenzachse bleibt durchgehend. Die am oberen Rand gezeigte FFT-Länge gilt für eine Teilmessung.

## Gleichzeitige Aufnahme

- Im Spektrumbetrieb sendet der FPGA pro Bin den höchsten Wert aus 64 FFTs ab 4 MHz, sonst aus acht FFTs. Kurze Messzeit und Sweep verwenden acht FFTs.
- Für REC, Audio und IQ-Trigger sendet RX0 zuerst 8192 sc16-Werte und dann ihr VRF1-Spektrum. Mit FIR / 2 sind es 16 384 Werte vor Dezimation. Die Mischbetriebsart verwendet Bit 3 des Modusregisters. Der DDC-Teiler muss mindestens zwei betragen. Der FIFO hat Platz für 4096 IQ-Werte.
- Bis 16 MHz Live-Span ist paralleles IQ möglich. Für Audio werden mindestens 384 kS/s benötigt. Bei kleineren Bereichen oder fest eingestellter IQ-Rate kann die sichtbare Punktzahl sinken. Ein Wechsel der Empfangsparameter unterbricht die Messung und beendet laufende Aufnahmen.

## Umschaltzeiten und 40 MHz Live-Span

Das geroutete Design hat eine Taktvorgabe von 25 ns für `rx_clk_mimo_bufr`. Bei 2,4 GHz Center, 40 MS/s und Peak ×64 kamen in 60,001 s 36 623 vollständige Pakete ohne Sequenz- oder Tickfehler an. Die Nutzlast betrug 5,015 MB/s. Der Binabstand beträgt 39 062,5 Hz. Die Messung belegt den digitalen Durchsatz. Die analoge Ebenheit bis zu den Bandgrenzen wurde nicht vermessen.

Die App hält das FPGA-Image geladen und verwendet den UHD-Empfangsstrom bei unveränderter Rate und unverändertem Takt erneut. Der 40-MHz-Takt passt zu 40, 20 und 10 MHz Live-Span. Für Sweeps bis 160 MHz nutzt die App höchstens 20 MHz pro Teilmessung, darüber höchstens 32 MHz. Jede Messung prüft die tatsächliche Frequenz und LO-Verriegelung.

Im Hardwaretest brauchte der erste Start 1,77 s. Wechsel zwischen 40, 20 und 10 MHz dauerten rund 50 bis 61 ms bis zur ersten Kurve des Workers. Beim Wechsel von 40 auf 80 MHz dauerte es 120 bis 130 ms bis zum ersten vollständigen Sweep mit 4096 Punkten aus 11 Abstimmungen. Zurück auf 40 MHz dauerte es rund 55 ms. Die Zeiten gelten für das betriebsbereite Gerät ohne GUI-Zeichenzeit. Andere Takte oder Filter können zusätzliche Wartezeit erfordern.

## Messungen mit dem kombinierten Image

Am 30.12.2026 bestätigte RX0 die oben genannten vier Live-Bereiche sowie 25 kHz, 2 und 32 MHz. Die 10-MHz-Detailmessung mit 4096 Punkten benötigte 11 Abstimmungen und 0,70 s. Full Span erfasste 189 760 Punkte über 485 Abstimmungen in 9,22 s und bei einem späteren Lauf mit parallelem Softwarebuild in 14,93 s. Die Zeiten sind Einzelmessungen.

Bei 32 MS/s und Peak ×64 kamen in 60,002 s 29 299 vollständige Pakete mit 4,012 MB/s Nutzlast an. Sequenz und Tickabstand waren lückenlos. Der Wechsel zwischen reinem Spektrum und REC bei unveränderter Frequenz und 8 MS/s durchlief 20 Starts mit zehn temporären Aufnahmen. Dateigröße, Samplezahl und Metadaten stimmten überein.

Der Vergleich von je 64 Gruppen mit einer unabhängigen FFTW-Berechnung derselben IQ-Werte ergab mittlere absolute Differenzen von 0,041 dB bei 2 MS/s (Hann) und 0,009 dB bei 16 MS/s (Rechteck). Berücksichtigt wurden Referenzbins über −100 dBFS. Der Trigger-Test bei 8 MS/s lieferte 88 192 IQ-Paare einschließlich je 5 ms Vor- und Nachlauf. Der mittlere absolute Unterschied zur eingefrorenen Gruppe lag bei 0,021 dB. Diese Vergleiche prüfen die digitale Berechnung, keine absolute HF-Kalibrierung.

Bei geschlossener App mit den unten aufgeführten Umgebungsvariablen prüfen. Die Vergleichs-FFT läuft ausschließlich im Testwerkzeug.

```powershell
.\build\span_rx.exe --hardware
.\build\span_rx.exe --hardware --mixed
.\build\span_rx.exe --hardware --wide
.\build\fpga_bench.exe --hardware 40 60
.\build\span_rx.exe --hardware --switches
.\build\realtime_test.exe --hardware
```

## Frühere Messung mit reiner Spektrumausgabe am 30.12.2026

B220 Mini, internes Taktsignal, 32 MHz Mastertakt, RX0 bei 433,92 MHz, 28 dB Gain, direkte Verarbeitung, Hann, Peak ×64. Gemessen mit `build\fpga_bench.exe`. Die Zeitmessung beginnt beim ersten vollständigen VRF1-Paket.

| Eingang | Dauer | Geprüfte Pakete | VRF1 MB/s | Lücken |
| ---: | ---: | ---: | ---: | ---: |
| 2 MS/s | 2,03 s | 63 | 0,251 | 0 |
| 4 MS/s | 2,02 s | 124 | 0,501 | 0 |
| 8 MS/s | 5,01 s | 612 | 1,003 | 0 |
| 16 MS/s | 2,00 s | 490 | 2,006 | 0 |
| 32 MS/s | 60,00 s | 29 299 | 4,012 | 0 |

Jede Gruppe ersetzt 65 536 komplexe sc16-Werte durch 8216 Byte inklusive VRF1-Kopf. Die Nutzdatenmenge sinkt um 96,87 %. Der sc16-Vergleichswert bei 32 MS/s beträgt rechnerisch 128 MB/s. CHDR- und USB-Overhead sind ausgenommen. 32 MS/s war die höchste angebotene Rate dieses früheren Builds. Die Messung belegt keine absolute Hardwaregrenze.

Der C++-Empfänger prüft Signatur, Modus, Sequenz, Verlustzähler, Sampleticks, Paketlänge, 48-Bit-Werte und UHD-Fehler. Er stoppt bei einer Abweichung. Den Test bei geschlossener App aus dem Projektverzeichnis wiederholen.

```powershell
$env:PATH="$HOME\radioconda\Library\bin;$env:PATH"
$env:UHD_IMAGES_DIR=(Resolve-Path .local\reference\B220-Images).Path
.\build\fpga_bench.exe --hardware 32 60
```

Für den Vergleich mit dem ursprünglichen IQ-Empfang im selben Terminal bei geschlossener App `.\build\fpga_compare.exe --hardware` ausführen. Die Messung verwendet 98 MHz Center, 8 MS/s und 28 dB Gain. Pro Pfad mittelt das Werkzeug 128 Peak-×64-Spektren in dB nach zwei verworfenen Gruppen. Es vergleicht den inneren Bereich der FFT ohne DC-Umgebung.

Am 30.12.2026 lag das Maximum in beiden Messungen bei 101 MHz. FFTW ergab −66,52 dBFS und der FPGA −66,44 dBFS. Der beste Versatz betrug 0 Bins, die Korrelation 0,9897 und der mittlere absolute Abstand 0,142 dB. Die Messungen erfolgen zeitversetzt an wechselnden Rundfunksignalen. Die Werte dienen dem Plausibilitätsvergleich und erlauben keine Aussage zur absoluten Pegelgenauigkeit.

Der Labortest mit 8 MS/s empfing für alle acht Flagkombinationen jeweils 64 Pakete mit passenden Tickabständen. Beim Freigeben des Geräts trat in den Windows-Python-Bindings UHD 4.8.0.0 ein Heapfehler auf. Der Fehler ließ sich bereits mit einem Registerlesezugriff reproduzieren. Der Python-Adapter sperrt diesen Pfad. Die App und der Benchmark verwenden die native C++-Schnittstelle und beendeten die Tests regulär.

## Schaltplan und Build

Der [Schaltplan miniRev0](https://github.com/NustyFrozen/LibreSDR-UHD-B220-Mini/blob/dadb9226d9db4e9ef284595a03c0e0d0890b79dc/miniRev0.pdf) stammt aus derselben Veröffentlichung wie das [gesicherte Original-Image](audit.md). Der [HDL-Stand](https://github.com/bkerler/LibreSDR_UHD_B220_Mini_FPGA/tree/9e5c301e6677b429a8217c9c0c3d12abd91826ff) enthält dieselbe PDF-Datei. Blatt 12 zeigt CFGBVS an GND und 1,8 V für Bank 0. [AMD UG912](https://docs.amd.com/r/2024.1-English/ug912-vivado-properties/CFGBVS) beschreibt diese Zuordnung und die elektrischen Grenzen.

Die geroutete Vorlage und der FFT-Entwurf stimmen bei allen 140 Anschlüssen in Pin, Richtung, I/O-Standard, Treiberstärke, Flankensteilheit und Pull-Konfiguration überein. Das Skript ordnet die Pins den Netznamen auf den PDF-Blättern 13–16 und 18 zu. Die Bezeichnung LED_USER_R verweist auf USER_LED_B. Beide sind LED-Signale. Der Abgleich prüft die Unterlagen und die Implementierung. Die tatsächlichen Versorgungsspannungen wurden nicht elektrisch gemessen.

Für den kombinierten Build das generierte Verzeichnis `src` und `rom.vhd` aus `build-fpga\board` in ein neues Verzeichnis `build-fpga\mixed` kopieren. Der [Phase-2-Build](phase2.md) liefert auch die Referenz. Die folgenden Befehle im neuen Verzeichnis ausführen. Für den Schaltplanvergleich PyMuPDF und `schematics\miniRev0.pdf` bereitstellen.

```powershell
$vivado = (Get-Command vivado.bat -ErrorAction Stop).Source
python ../../fpga/scripts/mux_board.py
& $vivado -mode batch -nojournal -source ../../fpga/scripts/mux_board.tcl
& $vivado -mode batch -nojournal -source ../../fpga/scripts/board_image.tcl -tclargs ../ref/src/libresdr_b210.runs/impl_1/libresdr_b210_routed.dcp routed.dcp mixed
python ../../fpga/scripts/check_pinout.py
Get-FileHash vectorrf_rx.bin
```

Der lokale Lauf nutzte den zuvor erzeugten Referenzbericht `reference.csv` mit SHA-256 `03bd6fadcb62b0f253018570f4ac47ad9184b8f3cfa5f864ff4d1a57ae474b42` anstelle des ersten Checkpoints. Vivado 2025.2 meldete 66 952 vollständig geroutete Netze, keine Routingfehler, 0,096 ns Setup- und 0,050 ns Hold-Reserve für geprüfte Pfade. Das Gesamtdesign verwendet 39 578 LUTs, 35 052 Register, 114,5 Block-RAM-Kacheln und 176 DSPs. Die [offenen Timing- und CDC-Befunde](phase2.md) zu Taktwechseln, externem PPS und unvollständigen I/O-Vorgaben bleiben bestehen. Der Test umfasst weder TX noch extern synchronisierten Betrieb.

Der [Optimierungsbericht vom 31.12.2026](ressourcen.md) beschreibt den zweiten Build, die PC-Messungen und die Grenzen der Validierung.

## Laden und Wiederherstellen

Die App prüft Referenzdateien, Seriennummer und SHA-256. Sie bevorzugt `.local\fpga\vectorrf_reduced.bin` (`ed1f7a8a8878e7fb12934ab930c6f6fb9d7ddcaf645f8c188efdfdeefa311346`). Fehlt diese Datei, verwendet sie das bisherige Image `.local\fpga\vectorrf_mixed.bin` (cc48e0a76c4889455b6f45a9faef64f870fc543e1aa081fc9762a98f9e0a88e5). Andere Builds müssen vor ihrer Verwendung gesondert geprüft werden. Der [UHD-B200-Treiber](https://github.com/EttusResearch/uhd/blob/v4.8.0.0/host/lib/usrp/b200/b200_impl.cpp#L451-L457) lädt das Image zur Laufzeit. Flash und EEPROM bleiben unverändert.

Stopp schaltet das User-Register zurück auf IQ. Die FPGA-Konfiguration bleibt flüchtig geladen. Der Roh-IQ-Durchsatztest und die übrigen Instrumente verwenden das gesicherte Original-Image. Bei blockiertem Empfänger die App schließen, USB trennen und wieder anschließen. Für einen neuen Spektrumstart lädt VectorRF das geprüfte kombinierte Image erneut.

## Digitaler Zoom

**F2 → Digitaler Zoom** ist standardmäßig aktiv. Beim Zoomen im Spektrum bleibt die Frequenz unter der Maus im Blick. Wenn das neue Empfangsfenster in den bisherigen Taktbereich passt, hält VectorRF den analogen Lokaloszillator (LO) und verschiebt die Mitte mit dem digitalen Mischer im FPGA. Bei einem Versatz zeigt die Statuszeile den LO an. Eine neue Mittenfrequenz per Eingabe, Taktgrenzen oder ein Sweep können eine Neuabstimmung erfordern. Die FFT läuft weiter auf dem FPGA.

### Messung am B220 Mini

Die [69 RX-Messungen](zoom-325-360.csv) umfassen die Span-Reihe (`span_rx --hardware --zoom`) und zwei Vergleiche mit zusätzlich `--lo` bzw. `--anchor`. Für jede Ansicht wurden die Pegel pro Bin über die Frames in dBFS gemittelt. Die CSV enthält den Median und das Maximum dieser Mittelwerte sowie die Frequenz des Maximums.

- Bei 342,5 MHz Center umfasst ein Span von 35 MHz den Bereich 325–360 MHz. Bei 8,75 MHz Span beginnt der Ausschnitt bei 338,125 MHz. Eine Linie bei 338 MHz liegt dann außerhalb.
- Beim Umstimmen um je 125 kHz wanderte die stärkste Linie von 338,005 über 338,968 auf 339,964 MHz. Beim Zurückstimmen erschien sie wieder bei 337,971 MHz. Das deutet auf ein Mischprodukt hin. Die Quelle bleibt offen.
- Bei festem LO von 342,5 MHz und Zoom auf 338 MHz blieb das Maximum in allen sieben Stufen von 35 bis 0,546875 MHz Span zwischen 337,959 und 338,023 MHz. Auch empfängerabhängige Linien können so sichtbar bleiben. Zur Gegenprobe den digitalen Zoom ausschalten und den Center leicht verschieben.
