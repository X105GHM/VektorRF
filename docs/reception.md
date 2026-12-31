# Funkimpulse, Aufnahme und GPU

## Eine eigene Fernbedienung messen

1. **Funkimpulse** auswählen oder mit `.\VectorRF.cmd --pulses` starten. Der Tab verwendet RX0 mit 2 MS/s. Die Sendefrequenz laut Geräteaufdruck einstellen. Voreingestellt sind 433,92 MHz und 28 dB Gain.
2. **Auto-Schwelle** eingeschaltet lassen. **Trigger starten** drücken und mit der Fernbedienung bis **BEREIT** warten. Während der ersten 60 ms ermittelt der Empfänger den Hintergrundpegel. Die Schwelle liegt ungefähr 12 dB darüber.
3. Die Taste einmal kurz drücken. Bei zu frühen Treffern die Automatik ausschalten und den angezeigten Schwellenwert um einige dB erhöhen. Bei ausbleibendem Treffer Frequenz und Empfangspegel prüfen.
4. Über **Folge** zwischen Wiederholungen wechseln. Das Diagramm zeigt die Zeit in Millisekunden. Die Tabelle darunter zeigt die Ein- und Ausschaltzeiten in Mikrosekunden.

Der Detektor mittelt jeweils 16 IQ-Werte. Die Auflösung beträgt 8 µs. Vier aufeinanderfolgende Messwerte bestätigen einen Pegelwechsel. Pausen ab 4 ms trennen Folgen. Nach 25 ms Ruhe oder spätestens nach 500 ms endet die Messung. Andere Signale im Empfangsband können ebenfalls auslösen.

## Was bedeutet ein Treffer?

Bei OOK schaltet der Sender den Träger ein und aus. VectorRF gruppiert die Einschaltzeiten (PWM) oder Pausen (PPM) in kurz und lang. Kurz entspricht 0, lang entspricht 1. Ein Fragezeichen kennzeichnet mehrdeutige Werte. Die Hexansicht fasst immer vier vollständige Bits zusammen. Bei unsicherer Zuordnung bleiben die Rohpulse sichtbar.

Für PWM vergleicht VectorRF die geschätzte Nutzbitzahl und beide Pulsbreiten mit drei lokalen Profilen in `src/protocols/pulses.cpp`. Die Zeitwerte stammen aus den verlinkten rtl_433-Decodern.

| Profil | Datenbits | Kurz / lang |
| --- | ---: | ---: |
| [SC226x / EV1527](https://github.com/merbanan/rtl_433/blob/master/src/devices/generic_remote.c) | 24 | 464 / 1404 µs |
| [x1527 / Chuango](https://github.com/merbanan/rtl_433/blob/master/src/devices/chuango.c) | 24 | 568 / 1704 µs |
| [Silvercrest](https://github.com/merbanan/rtl_433/blob/master/src/devices/silvercrest.c) | 32 | 264 / 744 µs |

Ein kurzer Abschlussimpuls vor einer langen Pause kann bei passender Länge als Synchronisation entfallen. Mehrere Profile können zugleich passen. Ein Kandidat belegt weder das Gerät noch die Bedeutung der Bits. Der Tab wertet keine FSK- oder Rolling-Code-Inhalte aus. Er arbeitet ausschließlich empfangend.

## IQ aufnehmen und später auswerten

Im Tab **Spektrum** einen Live-Bereich wählen. **REC** startet und beendet die Aufnahme. Für die spätere Pulsanalyse einen Span bis 2 MHz und unter F1 eine IQ-Rate von **2 MS/s** wählen, kurz vor dem Tastendruck aufnehmen und danach unter **Funkimpulse → CF32 öffnen** die Datei laden. Die Analyse stoppt beim ersten Treffer.

VectorRF schreibt das gesamte abgetastete Band des aktiven Kanals unter `Dokumente\VectorRF`. Die Datei `.cf32` enthält abwechselnd I und Q als Float32 Little Endian. Die zugehörige `.cf32.json` enthält Zeitstempel, Empfangseinstellungen, Samplezahl und Fehlerstatus. Bei 2 MS/s entstehen 16 MB/s, bei 8 MS/s rund 3,84 GB pro Minute. Den Dateipfad zeigt der Tooltip am Aufnahmestatus.

Stopp, Tabwechsel und Änderungen mit Messneustart beenden REC. Bei Empfangslücken, zu langsamem Laufwerk oder weniger als 512 MiB freiem Speicher stoppt die Aufzeichnung mit Fehlermeldung. Die bis dahin geschriebenen Daten bleiben erhalten.

## Wasserfall und Ton

- **F5 TRACE** blendet den Wasserfall ein. Mit dem Mausrad im Diagramm bis zu 30 Sekunden zurückblättern. Ein Klick in den Wasserfall zeigt wieder die neuesten Zeilen. Bei einem Messneustart beginnt ein neuer Verlauf.
- **F8 DEMOD** bietet [analoge und digitale Sprachprofile](voice.md). Der Kanalfilter begrenzt das IQ-Signal vor der Demodulation. Der Sprachfilter begrenzt den Ton auf 300 Hz bis 3,4 kHz. Die Rauschsperre bei freiem Kanal erhöhen, bis das Rauschen verstummt. Anschließend prüfen, ob leise Signale noch hörbar sind.

## GPU und FPGA

Die GPU zeichnet die Diagramme über OpenGL. Der FPGA verarbeitet die Spektren im Live-Betrieb und beim Sweep. Audiofilter, Demodulation und Protokollauswertung laufen auf der CPU.

Im lokalen Vergleich mit 4096 Punkten ohne Überlappung verarbeitete FFTW rund 222 MS/s und die RTX 2070 über OpenCL rund 40 MS/s. Der Test umfasst auch den Datentransfer. Diese Werte beschreiben die Analyse im Speicher. Für die erreichbare Empfangsrate am Board dient der USB-Test.

Der VHDL-Kern `pulse_rx.vhd` berechnet die Leistung, prüft die Schwellen und misst die Zeit zwischen Flanken. Die Aufgaben `Pulse` und `PulseCore` in `tools/fpga.ps1` prüfen Simulation und isolierte Implementierung. Am Ziel von 100 MHz benötigte der Kern 117 LUTs, 145 Register und zwei DSP-Blöcke. Der Test umfasst keine Boardanschlüsse. Bei Funkimpulsen verwendet das B220 das [gesicherte Original-Image](audit.md). Die PC-Software erkennt die Pulse. Der Tab [Spektrum](board-fft.md) nutzt den auf dem Board geprüften Spektrumskern.
