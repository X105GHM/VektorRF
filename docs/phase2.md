# Phase 2 · FPGA-Empfangspfad

Stand 30.12.2026. **Spektrum** empfängt VRF1-Spektren über USB vom B220 Mini. Der [Hardwarebericht](board-fft.md) dokumentiert den neuen Live-Pfad, den Pinabgleich und die realen Messungen. Die folgenden Abschnitte beschreiben die vorausgegangene Simulation und Implementierung.

## Reproduzieren

Im Projektordner mit Python 3, NumPy und Vivado 2025.2 arbeiten. Das Skript sucht Vivado über `XILINX_VIVADO`, den Suchpfad oder eine lokale Pfadangabe in `.local/vivado-bin.txt`. Mit `-VivadoBin` lässt sich das Verzeichnis der Vivado-Programme direkt angeben. Die folgenden Schritte benötigen kein SDR.

```powershell
.\build.cmd
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools\fpga.ps1 -Task Sim
.\VectorRF.cmd --vrf build-fpga\verify\validated.vrf
```

Der erste Testton liegt bei 8 MS/s auf +570,3125 kHz mit −6,02 dBFS. Die zehn Pakete stammen aus verschiedenen Tests, teils mit neuer Sequenznummer ab null. Paket 2 dokumentiert eine absichtlich verworfene Gruppe.

| Aufgabe für `-Task` | Funktion |
|---|---|
| `Sim` | Generiert ROM und Testdaten, simuliert VHDL-2008, vergleicht jedes Wort und ruft C++-Decoder und Benchmark auf. |
| `Verify` | Prüft die vorhandene Simulationsausgabe gegen neu erzeugte Referenzwerte. Nach RTL-Änderungen zuerst `Sim` ausführen. |
| `Replay -IqFile <Pfad>` | Simuliert eine gespeicherte Gruppe mit 8192 vorzeichenbehafteten Little-Endian-Int16-Paaren I, Q. Die fc32-Aufnahmen der GUI haben ein anderes Format. |
| `Core` | Synthetisiert und routet den einzelnen Kern für xc7a200tfbg484-2 mit 10 ns Taktperiode. |
| `Mux` | Prüft die gemischte Ausgabe aus IQ und Spektren sowie die Rückkehr zum IQ-Durchlauf. |
| `Framer` | Prüft endlichen RX-Auftrag, CHDR-Paketgrenzen, Endmarke, Wortfolge und Rückstau mit den unveränderten Verilog-Modulen der Vorlage. |
| `Reference`, `Board` | Exportieren getrennte Vivado-Projekte ohne bzw. mit DSP-Erweiterung. Beide enden nach dem Routing mit Berichten. |
| `Audit -Checkpoint <DCP>` | Prüft einen gerouteten Board-Entwurf mit DSP. Erstellt gesonderte Timing-Berichte für Pfade von und zu den Spektrumsregistern. Optional führt `-Reroute` ein neues Routing in einem eigenen Ordner aus. |
| `Clocks -Checkpoint <DCP>` | Prüft die Taktübergänge zwischen Bus, Referenz-PLL und Radio in beiden Richtungen. Funktioniert für die Vorlage und die Erweiterung. |
| `RxVector` | **Zugriff auf das reale SDR** über Radioconda. Prüft die Image-Hashes, empfängt RX0 bei 2437 MHz, 28 dB und 8 MS/s und simuliert die letzten 8192 von 16384 Samples. Andere Empfänger vorher schließen. |

Für Framer und Board-Builds wird eine lokale Kopie der [HDL-Vorlage](https://github.com/bkerler/LibreSDR_UHD_B220_Mini_FPGA/tree/9e5c301e6677b429a8217c9c0c3d12abd91826ff) benötigt. Falls `.local/hdl` fehlt, einmalig `git clone --no-checkout https://github.com/bkerler/LibreSDR_UHD_B220_Mini_FPGA.git .local/hdl` ausführen. Das Skript exportiert genau den verlinkten Commit. Nur Arbeitskopien unter `build-fpga` werden angepasst. Der Build aktualisiert gesperrte IP bei Bedarf im exportierten Projekt. Keine Bitstream-Erzeugung, Programmierung oder Flash-Befehle.

## Signalverarbeitung

- Der Ausgang des digitalen Abwärtsmischers (DDC) liefert I oben und Q unten in einem 32-Bit-Wort. Der Kern akzeptiert bis zu ein gültiges Sample pro Radiotakt. Alle neuen Stufen arbeiten in derselben Taktdomäne.
- Optionaler 31-Tap-Halbbandfilter mit 15 Samples Gruppenlaufzeit. Die Dezimation behält die Eingänge 0, 2, 4 usw. nach dem Filter. Der Zeitstempel bezeichnet den ersten Eingang ohne Laufzeitkorrektur. Aus den quantisierten Koeffizienten ergeben sich maximal 0,0131 dB Abweichung bis 0,18 Fs und höchstens −57,07 dB von 0,32 Fs bis 0,5 Fs. Die Übergangszone am Rand des halbierten Spans beachten.
- Periodisches Hann- oder Rechteckfenster. Zehn Radix-2-DIF-Stufen mit Verzögerungsspeichern berechnen 1024 Punkte ohne Überlappung. Jede Stufe halbiert das Ergebnis. Die 25-Bit-Komponenten haben 23 Nachkommabits im Direktpfad und 22 mit FIR. Koeffizienten nutzen 16 Nachkommabits. Für endliche Testvektoren spült ein zusätzliches Nullfenster die Pipeline.
- Pro Bin bleibt das Maximum von I² + Q² über 8 oder 64 FFTs erhalten. Die Ausgabe reicht von −Fs/2 bis knapp unter +Fs/2 bezogen auf die Rate nach Dezimation. Die Spitzenwerte verschiedener Bins können aus verschiedenen Zeitpunkten stammen. Für Phaseninformationen oder Einzelereignisse IQ sichern.

## VRF1 über UHD

Nur Kanal 0 enthält die Erweiterung. Die übrigen Datenpfade der Vorlage bleiben unverändert. `fpga/scripts/capture.py` erwartet einen bereits geöffneten, exklusiv verfügbaren Empfänger mit inaktivem RX und [UHD-Benutzerregistern](https://github.com/EttusResearch/uhd/blob/v4.8.0.0/host/lib/usrp/b200/b200_impl.cpp#L831-L840). Das Laborwerkzeug prüft `peek64(8) == 0x0001000031465256` sowie ein freies Register 0. Die [Adressen sind Byteoffsets](https://github.com/EttusResearch/uhd/blob/v4.8.0.0/host/lib/usrp/cores/user_settings_core_3000.cpp#L33-L63).

Im Stillstand aktiviert `poke32(0, 0x56520100 | flags)` den Spektrumpfad. Bit 0 schaltet FIR und Halbierung ein, Bit 1 wählt 64 statt 8 FFTs, Bit 2 Rechteck statt Hann. Andere Moduscodes reichen IQ durch. Der Adapter nutzt sc16 auf Host und Leitung, rekonstruiert I und Q als Bitmuster und setzt das Register auch nach Empfangsfehlern zurück. Die Anwendung öffnet VRF1-Dateien offline und empfängt über die native C++-Schnittstelle live. Bei UHD 4.8.0.0 unter Windows ist der Python-Registerzugriff für reale Geräte wegen eines Speicherfehlers beim Beenden gesperrt.

| Wort ab 0 | Inhalt, je 32 Bit Little Endian |
|---|---|
| 0 | Kennung `0x31465256` |
| 1 | `0x010A0000 OR (FFT-Anzahl << 8) OR flags` |
| 2 | Sequenznummer ab 0, einschließlich ausgelassener Gruppen |
| 3 und 4 | Erster Eingangstick der Gruppe, niederwertiges Wort zuerst |
| 5 | Verworfen seit Empfangsstart, kumulativ |
| 6 bis 2053 | 1024 Leistungen, jeweils 48 Bit in zwei Wörtern, unteres Wort zuerst, oberste 16 Bit null |

Die Leistung hat 42 Nachkommabits. Zur Umrechnung in dBFS durch 2⁴² bei Rechteck oder 2⁴⁰ bei Hann teilen und 10 log₁₀ bilden. Untergrenze der Anzeige ist −160 dBFS. Mittenfrequenz und Eingangsrate getrennt protokollieren.

Bei blockiertem Ausgang hält der Kern das laufende Paket stabil. Ist der Puffer zu Beginn der letzten FFT einer Folgegruppe belegt, entfällt diese Gruppe vollständig. Die Board-Vorlage nimmt jedes Wort unmittelbar an. Bei vollem Framer greift ihre eigene UHD-Überlaufbehandlung. Deshalb zusätzlich zu den VRF1-Zählern die UHD-Metadaten prüfen.

## Ergebnisse und Grenzen

Die XSim-Ausgabe vom 31.12.2026 stimmt in 20 540 Wörtern aus zehn Paketen bitgenau mit dem Python-Festkommamodell überein. NumPy prüft die komplexe FFT separat. Der gemischte Verilog/VHDL-Test überträgt 2054 Wörter in neun CHDR-Paketen mit 256 Wörtern pro vollem Paket. Im zweiten Lauf verteilen sich zwei VRF1-Gruppen auf drei CHDR-Pakete mit maximal 2044 Wörtern. Die USB-Hardware ist dabei nicht beteiligt. Der Python-Adapter wird mit UHD-Bindings und einem nachgebildeten Empfänger getestet.

Bei der Aufnahme vom 29.12.2026 stimmen alle 2054 simulierten Wörter mit dem Modell überein. Der größte Abstand zur FFTW-Auswertung liegt bei 0,103 dB an Bin 547 (−88,26 dBFS). Das ist eine einzelne Gruppe. Nahe der Quantisierungsgrenze können größere relative Fehler auftreten. Die 0,2-dB-Prüfschwelle im Benchmark gilt für den Testvektor und ist keine Gerätespezifikation.

| Test auf dem PC, Release | CPU-FFT und Peak | VRF1 dekodieren | Max. Abstand |
|---|---:|---:|---:|
| Testsignal | 30,38 µs | 9,55 µs | 0,0021 dB |
| Aufnahme im Replay | 37,14 µs | 10,08 µs | 0,1030 dB |

Median aus neun Läufen zu je 2000 Wiederholungen, 8 × 1024 Hann inklusive dBFS, ohne Empfang und Darstellung. Die CPU-Zeiten schwanken mit der Systemlast.

| 8 MS/s Eingang | Nutzlast inkl. VRF1-Kopf, ohne CHDR/USB | Faktor gegenüber sc16 |
|---|---:|---:|
| IQ | 32 MB/s | 1 |
| Peak über 8 FFTs | 8,023 MB/s | 3,99 |
| Peak über 64 FFTs | 1,003 MB/s | 31,91 |
| FIR / 2 und 64 FFTs | 0,501 MB/s | 63,81 |

Jede Gruppe ergibt 8216 Byte. Mehr FFTs pro Gruppe verlängern das Zeitintervall von 1,024 auf 8,192 ms. Mit zusätzlicher Dezimation halbiert sich der Span und das Intervall steigt auf 16,384 ms.

## Implementierung und nächste Prüfung

Der einzelne Kern belegt nach dem Routing 6081 LUTs, 1527 Register und 76 DSPs, ohne Block-RAM. Alle 9512 routbaren Netze sind verbunden. Bei 100 MHz betragen die Reserven 1,235 ns für Setup und 0,086 ns für Hold. Dies ist ein isolierter Test ohne reale Ein- und Ausgangswege und ohne vollständigen Taktbaum.

### Gesamtes Board in Vivado 2025.2

| Gerouteter Entwurf | LUTs | Register | RAMB36-Äquivalente | DSPs | Setup | Hold |
|---|---:|---:|---:|---:|---:|---:|
| Externe Vorlage | 30267 | 33019 | 115,5 | 100 | 0,243 ns | 0,050 ns |
| Vorversuch mit Q21 | 36316 | 34602 | 115,5 | 176 | 0,101 ns | 0,050 ns |
| Aktuell mit Q23/Q22 | 39503 | 34994 | 110,5 | 176 | 0,049 ns | 0,050 ns |

Die aktuelle Fassung verwendet eine laufzeitoptimierte Synthese und zunächst eine schnelle Platzierung. Der erste Quick-Durchlauf verfehlte Setup und Hold. Nach physischer Optimierung und erneutem Routing mit unveränderten Zeitvorgaben sind alle 66796 routbaren Netze verbunden. Kein geprüfter Pfad verletzt Setup oder Hold. Unterschiede in der Speicherbelegung hängen auch von den Syntheseoptionen ab.

Der knappste Setup-Pfad liegt in der 200-MHz-Logik der Vorlage. Pfade zu den neuen DSP-Registern haben mindestens 0,149 ns Setup-Reserve, ausgehend von den DSP-Registern sind es 1,830 ns. Die minimale Hold-Reserve beider Gruppen beträgt 0,053 ns. Der aktuelle lokale Prüfstand liegt in `build-fpga/audit-20261229-224739/revised.dcp`. Der erste Quick-Checkpoint unter `final` und der ältere Stand unter `board` dienen nur dem Vergleich.

**Offene Risiken** betreffen die Taktbeziehungen und die physische Platine. Beide Varianten und die Vorlage zeigen je neun kritische Methodikmeldungen. Vier betreffen die Beziehung der 100- und 200-MHz-Takte zum MIMO-Radiotakt, fünf den fehlenden Takt am 10-MHz-Zähler und dessen Synchronisation. 137 Pins haben keine maximale Laufzeitvorgabe. Für 63 Eingangssignale und 91 Ausgangssignale fehlen Verzögerungsvorgaben. Im ursprünglichen Checkpoint fehlen CFGBVS und CONFIG_VOLTAGE. Der Bitstream-Build setzt beide nach dem Schaltplan.

Der Radiotakt wird über einen BUFGMUX umgeschaltet. Der allgemeine CDC-Bericht für die beiden möglichen Radiotakte erreicht beim erweiterten Entwurf das Limit von 100000 Endpunkten. Tatsächliche Taktwechsel und die bestehenden Ausnahmen müssen separat geprüft werden. Die Timing-Reserven gelten ausschließlich für die derzeit geprüften Pfade.

### Taktübergänge im Detail

Am 30.12.2026 wurden Bus und Referenz-PLL getrennt von den beiden Radiotakten ausgewertet. Das umgeht für diese Pfade das Berichtslimit. Die Berichte `into_radio.txt` und `from_radio.txt` unter `build-fpga/clocks-ref` und `build-fpga/clocks-dsp` lassen sich mit `Clocks` neu erzeugen.

- Die Anzahl der unbekannten Übergänge zum Radio (CDC-1) steigt von 36 auf 40. Zwei zusätzliche Pfade zum PPS-Eingang des Zeitgebers auf Kanal 1 erscheinen für beide Radiotakte. Sie kommen von der PPS-Auswahl und vom lokalen Sekundenimpuls. In beiden Entwürfen liegen die übrigen Meldungen dieser Klasse am Zeitgeber und an den GPIO-Registern.
- Vier Meldungen pro Richtung (CDC-11) betreffen die Verteilung des Resets an die FIFO-Synchronisation. Keiner der kritischen Endpunkte dieser Teilprüfung liegt im neuen `spectrum_path.vrf`. Das schließt Fehler auf ungeprüften Pfaden nicht aus.
- Vor einem Einsatz beide Zeitgeber auf dieselbe PPS-Flanke prüfen. Die Vorlage wertet in `timekeeper_legacy.v` bereits die erste Abtaststufe zur Flankenerkennung aus. Eine Änderung der Synchronisation beeinflusst die Zeitstempel und erfordert einen Vergleich beider Kanäle.

Der [Board-Test](board-fft.md) ergänzt diesen Entwurfsstand um den Schaltplanabgleich und die flüchtige Konfiguration. Die offenen Methodik- und CDC-Befunde bleiben für andere Takte und externe Synchronisation relevant.
