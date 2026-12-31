# Spektrumanalyse und Trigger

Die [Board-FFT](board-fft.md) liefert Spektren für Live und Sweep. Für Trigger, REC und Audio kommen die IQ-Daten derselben Messung hinzu. Die folgenden Analysefunktionen gelten für den simultan empfangenen Bereich.

## Einstieg

1. `.\VectorRF.cmd --center 100MHz --span 2MHz` startet den Live-Empfang. Unter **F4 BW** das Fenster und unter **F5 TRACE** den Detektor wählen.
2. Unter **F7 TRIG** die Frequenzmaske relativ zur Mitte einstellen. Schwelle in dBFS wählen und den Einzeltrigger starten. Nach dem Treffer die IQ-Daten speichern.
3. **Live** startet die fortlaufende Analyse. Ein Klick in die Kurve setzt den Marker, ein Doppelklick stimmt auf den gewählten Bin ab.

## Bandbreite und Traces

**RBW** bezeichnet hier die äquivalente Rauschbandbreite des FFT-Fensters. Sie ist von dessen 3-dB-Breite zu unterscheiden. Für die Rate Fs, Länge N und Fensterwerte w gilt

```text
Binabstand = Fs / N
ENBW in Bins = N × Σ(w²) / (Σw)²
RBW = Binabstand × ENBW in Bins
```

Hann bei 200 kHz Bandbreite und 1024 Punkten ergibt 195,3125 Hz Binabstand und 292,969 Hz RBW. Bei Rechteck entspricht die RBW dem Binabstand. Für feinere RBW-Ziele plant die App einen zeitversetzten Sweep. Ein Stern kennzeichnet ein verfehltes Ziel. Die Untergrenze der Abtastrate und das Limit von 16 384 angeforderten Punkten begrenzen die Verfeinerung.

Der FPGA meldet pro Bin die Spitzenleistung aus 8 oder 64 aufeinanderfolgenden FFTs. Detektoren, Kanalpegel, Filter und Trigger arbeiten auf diesen Spitzen. Insbesondere ergibt RMS über Gruppenmaxima einen höheren Rauschpegel als RMS über alle einzelnen FFTs.

**VBW** ist die 3-dB-Grenze eines einpoligen Tiefpasses auf der linearen Binleistung. Er wird bei jeder FFT-Gruppe aktualisiert. Die wirksame Grenze liegt höchstens bei der halben Gruppenrate. Kanalintegration, Trigger und Persistenz nutzen die ungeglättete Leistung.

| Einstellung | Bedeutung |
|---|---|
| Peak + / Peak − | Pro Bin größter oder kleinster Wert im aktuellen Anzeigeintervall |
| RMS / Sample | Mittlere Leistung bzw. letzte Gruppe im Intervall |
| Clear / Write | Überschreibt den Trace mit dem aktuellen Detektorergebnis |
| Max Hold / Min Hold | Extremwert je Bin über alle Intervalle seit Start oder Reset |
| Average | Arithmetisches Mittel der linearen Detektorergebnisse, jedes Intervall gleich gewichtet |
| Separater Max-Hold-Knopf | Violette Zusatzkurve der tatsächlich angezeigten Frames |

Ein Intervall dauert typischerweise 33 ms. Änderungen der Analyseparameter und **Trace zurücksetzen** starten den Empfang neu. Eine erkannte Datenlücke beendet die Messung.

## Kanalleistung und Abgleich

Unter **Trigger** bestimmen Offset relativ zur Mittenfrequenz und Breite den farbig markierten Messkanal. Er muss im abgetasteten Band liegen und mindestens einen Bin breit sein. Die Kanalintegration gewichtet angeschnittene Randbins anteilig, korrigiert die Fensterbandbreite und mittelt die lineare Leistung über die Gruppen im Intervall. Beim Treffer gilt die Leistung der auslösenden Gruppe. Signale an den Kanalgrenzen unterliegen der Fensterverbreiterung.

Für **F3 AMPT → Pegel abgleichen** eine stabile Referenz mit bekanntem Pegel am RX-Eingang im Messkanal verwenden. Die Differenz zwischen bekannter Kanalleistung in dBm und gemessener Kanalleistung in dBFS wird als Korrektur in `.local/receiver.ini` gespeichert. **Löschen** entfernt den aktuellen Abgleich. Nur der Kanalwert erhält eine dBm-Schätzung. Marker, Schwelle und Diagramm bleiben in dBFS.

Der Abgleich ist an Seriennummer, Kanal, Frequenz, Rate, Gain, Bitbreite, FFT-Größe, Fenster und Messband gebunden. Bei geändertem externem Signalpfad erneut abgleichen. Die Simulation, Triggerwerte, IQ-Aufnahmen und Messungen mit erkannten Verlusten verwenden keine Korrektur. Es liegt keine rückführbare absolute Amplitudenkalibrierung vor.

## Echtzeitspektrum und Trigger

**Kurze Messzeit** begrenzt die Gruppe auf 8 FFTs. Bei 8 MS/s ergibt das 1,024 ms pro Gruppe. Die Anzeige darf Frames überspringen. Sequenz- oder Zeitfehler stoppen den Empfang.

**Persistenz** zeigt den Anteil der Gruppen je Pegel und Frequenzspalte. Pro Gruppe geht der stärkste Bin jeder der 512 Spalten in ein Histogramm mit 1-dB-Stufen ein. Die Gewichtung klingt mit 650 ms Zeitkonstante in der IQ-Zeitachse ab. Blau steht für seltene, Rot für häufige Belegung. Im Wasserfall zeigt der Mauszeiger Frequenz und Zeitabstand der Zeile zur neuesten Anzeige.

**Einzeltrigger** löst aus, sobald nach gefülltem Vorlauf mindestens ein Bin im rechteckigen Frequenzbereich die Schwelle erreicht. Ein schon anliegendes Dauersignal kann sofort auslösen. Der Trefferindex beschreibt den Anfang der auslösenden Achtergruppe im aktuellen Stream. Das IQ-Format entspricht der normalen `.cf32`-Aufnahme. Es enthält Vorlauf, die vollständige Gruppe mit 8192 IQ-Werten (16 384 bei FIR / 2) und Nachlauf. Beide Zeiten sind von 0 bis 100 ms einstellbar. Vor einem neuen Einzeltrigger oder Quellenwechsel den Treffer exportieren. Bei einer erkannten Lücke bricht die Messung ab.

## Prüflauf

`.\build.cmd` prüft Analyse, simulierte Aufnahme, Abgleichlogik, Trigger-Demo und weitere Regressionstests ohne Gerät. Für den zusätzlichen RX-Test nach Einrichtung der [Hardwarevariablen](architecture.md#reproduzierbare-tests) `.\build\realtime_test.exe --hardware` ausführen.

Der Test rekonstruiert die Spitzenwerte der auslösenden Gruppe aus den mitgeschnittenen IQ-Daten. Für die Überprüfung der absoluten Pegel und der Triggerempfindlichkeit fehlt eine bekannte externe Quelle.
