# Ressourcen und Messqualität am 31.12.2026

Die Messung verwendet den B220 Mini, RX0 / RX2, USB 3, internen Takt und das flüchtig geladene [Board-Image](board-fft.md#laden-und-wiederherstellen). Der bisherige Bitstream bleibt lokal erhalten.

## FPGA

Beide Varianten wurden mit Vivado 2025.2 für den XC7A200T gebaut. Die Tabelle vergleicht jeweils die gerouteten Designs.

| Bereich | Bisher | Optimiert |
|---|---:|---:|
| FFT-Empfangskern, LUTs | 6 081 | 4 048 |
| Kern, DSP48 | 76 | 68 |
| Kern, Register | 1 527 | 1 632 |
| Kern, BRAM-Kacheln | 0 | 3 |
| Gesamtdesign, LUTs | 39 578 | 37 455 |
| Gesamtdesign, DSP48 | 176 | 168 |
| Gesamtdesign, Register | 35 052 | 35 154 |
| Gesamtdesign, BRAM-Kacheln | 114,5 | 117,5 |
| Gesamt, Setup-Reserve | 0,096 ns | 0,170 ns |
| Gesamt, Hold-Reserve | 0,050 ns | 0,050 ns |

Die beiden 48-Bit-Puffer für Spitzen und Ausgabewerte nutzen synchrone Block-RAMs mit vorgezogenem Lesen. Bei Rückstau bleibt das aktuelle Wort stabil. Die beiden letzten FFT-Stufen brauchen nur Durchleitung oder eine Rotation um −90°. Vorzeichenwechsel und Vertauschung der Komponenten ersetzen acht Multiplizierer. Pipeline-Latenz, 25-Bit-Datenpfad, Fenster, 1 024 Bins, Gruppierung und VRF1-Format bleiben erhalten.

## Prüfung

- `.\tools\fpga.ps1 -Task Sim` vergleicht zehn Pakete mit dem Festkommamodell. Alle 20 540 Wörter stimmen überein, einschließlich beider Fenster, beider Gruppengrößen und beider FIR-Modi. Das gespeicherte B220-Testsignal ergab im Replay ebenfalls 2 054 identische Wörter.
- `.\tools\fpga.ps1 -Task Mux` prüft die IQ-Reihenfolge, Paketgrenzen, Sequenzen und Zeitstempel im gemischten Datenstrom.
- Alle 65 541 routbaren Netze sind verbunden. Alle 140 Anschlüsse stimmen mit dem bisherigen Design und dem Schaltplan überein. Die Timing-Reserven gelten für die geprüften Pfade. Die bereits dokumentierten [Einschränkungen der Takt- und I/O-Prüfung](phase2.md) bleiben bestehen. Ein JTAG-Debugger wurde nicht verwendet.
- `span_rx --hardware --wide` prüfte 40, 20, 10, 40, 80, 40, 80 und 40 MHz bei 2,4 GHz. Bei einer Teilabstimmung wich der analoge LO um −2,024466 Hz ab, nach DDC-Korrektur blieben −0,003496 Hz. VectorRF prüft die resultierende Frequenz mit unverändertem Grenzwert von 2 Hz. Bei festem LO wird dessen Istwert mit der vorherigen Abstimmung verglichen.
- Die Messung von 70 MHz bis 6 GHz benötigte 485 Abstimmungen für 189 760 Punkte und dauerte 8,63 s. Bei 200 kHz Span betrug der Binabstand 195,31 Hz, bei 5 kHz 4,88 Hz. Bei 1 kHz Span bleiben 210 Punkte mit 4,77 Hz Abstand. Unterhalb der analogen Mindestbandbreite von 200 kHz übernimmt der digitale Pfad die weitere Eingrenzung.
- Am Board lieferte `fpga_bench --hardware 40 60` in 60,001 s genau 36 623 geprüfte Pakete bei 40 MS/s und 5,015 MB/s Nutzlast ohne Lücken. `span_rx --hardware --mixed` verglich je 65 536 Bins mit einer unabhängigen FFTW-Berechnung derselben IQ-Daten. Die mittlere absolute Differenz für Referenzbins über −100 dBFS betrug 0,0203 dB bei 2 MS/s (Hann) und 0,0046 dB bei 16 MS/s (Rechteck). Das prüft den digitalen Pfad. Die analoge Empfindlichkeit und absolute HF-Kalibrierung wurden nicht vermessen.

## PC und Anzeige

Der Decoder verarbeitet die 48-Bit-Werte bis zur Anzeige als lineare Leistung. Damit entfallen eine logarithmische Umrechnung und ihre Umkehr bei jedem Paket. Der Analyzer verarbeitet jede Gruppe. Die GUI wird bei neuen Messdaten benachrichtigt. Der Wasserfall hält bis zu 30 Sekunden an Pegeln vor und aktualisiert seine sichtbaren Bildkacheln nach Bedarf. Änderungen des Referenzpegels erhalten den Verlauf. Die Kurve wird ohne zeitliche Interpolation gezeichnet.

Messung bei 342,5 MHz mit sichtbarer OpenGL-Oberfläche und Standardfenster von 1360 × 820. Der zweite Lauf nutzte das PMR446-Demodulationsprofil stumm auf derselben Mittenfrequenz als Rechenlast. Es wurden keine Gespräche aufgenommen.

| Last | CPU vorher → nachher | Privater Speicher vorher → nachher |
|---|---:|---:|
| 35 MHz Live | 50,8 → 41,0 % | 202,7 → 188,5 MiB |
| 2 MHz mit PMR-Demodulation | 71,8 → 59,5 % | 200,6 → 190,4 MiB |

Das sind Einzelmessungen. Die CPU-Last schwankte in Zwischenläufen während Vivado aktiv war. Bei 35 MHz blieben rund 34 180 FFT/s und 4,388 MB/s erhalten. Die Audiostatistik meldete keine verworfenen Blöcke. Der C++-Test prüft die Umrechnung über alle 48 Bitpositionen und die Abweichung zur direkten Berechnung in dB. Die Messdaten werden für die Anzeige weder zeitlich geglättet noch interpoliert.

Für Vergleichsmessungen VectorRF schließen und im Projektverzeichnis nacheinander ausführen. Bis zum Abschluss das Fenster sichtbar und unverändert lassen.

```powershell
.\benchmarks\measure-ui.ps1 -Hardware
.\benchmarks\measure-ui.ps1 -Hardware -Pmr
```

Die Messung startet nach dem ersten Live-Status und vier Sekunden Warmlauf. Die CPU-Angabe ist die Prozesszeit pro verstrichener Sekunde, bezogen auf einen logischen Kern. Die letzte Zeile pro Lauf fasst rund 15 Sekunden zusammen. Hintergrundlast, GPU-Treiber und Fenstergröße beeinflussen das Ergebnis.
