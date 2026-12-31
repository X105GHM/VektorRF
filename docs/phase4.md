# Phase 4 · Vektornetzwerkanalyse

Stand 30.12.2026. **TX ist gesperrt.** VectorRF öffnet ausschließlich Empfangsstreams. Die eigene VHDL-Logik wird nur simuliert. Die beiden RX-Kanäle des B220 Mini wurden gemeinsam geprüft. Eine kalibrierte Messung an einem realen Prüfling steht aus.

## Separate Testanwendung ohne SDR

```powershell
.\build\instrument_test.exe --vna --simulate
```

Der Test benötigt die Qt- und UHD-Pfade der Build-Umgebung. Die Simulation erzeugt Mehrton-IQ-Daten für eine Referenz und einen Messzweig einschließlich Fehlanpassung und Direktanteil. Sie lädt die Standards und ein passives Zweitor. Bei 2437 MHz liegen im Modell rund −0,771 dB Durchgang und −87,84° Phase vor. Das Menü zwischen **Rohverhältnis**, **Through / OSL** und **SOLT · Zweitor** zeigt die Wirkung des Abgleichs. Nach Änderungen des Frequenzrasters **Simuliertes Zweitor laden** wählen.

- **S21** und **S12** zeigen die Übertragung in beiden Richtungen. **S11** und **S22** zeigen die Reflexion am jeweiligen Port.
- Ein Klick in die Kurve oder der Schieberegler bewegt M1. Bei Smith und Polar wird der nächste Kurvenpunkt gewählt.
- Betrag, Phase, entfaltete Phase, Gruppenlaufzeit, Real- und Imaginärteil sowie Polar sind für alle Pfade verfügbar. Für die Reflexion ergänzen Smith, VSWR, Rückflussdämpfung und komplexe Impedanz die Ansicht. Die Einfügedämpfung gilt für den Durchgang.
- Unter **Ebenen** Laufzeit und Verlust je Port für den einfachen Weg eintragen. Das Modell kompensiert eine konstante Dämpfung und eine lineare Phasenverzögerung. Bei Reflexion zählt der betreffende Weg doppelt. Bereits abgeglichene Leitungen nicht ein zweites Mal kompensieren.

## Reale S21-Messung mit externer Quelle

`.\VectorRF.cmd --vna` öffnet den Modus ohne laufenden Empfang. Die Auswahl **B220 Mini · 2 RX** verwendet für beide Kanäle den UHD-Antennennamen RX2. Physische Buchsenbelegung und zulässige Pegel vor dem Anschluss am konkreten Board prüfen. Eine digitale Übersteuerungsprüfung kann Schäden am analogen Eingang nicht verhindern.

1. Einen geeigneten leitungsgebundenen, gedämpften und abgeschlossenen Aufbau verwenden. Eine kontinuierliche externe Quelle muss das Messband abdecken. RX0 bekommt die gemeinsame Referenz. RX1 erfasst das Ausgangssignal des Messzweigs. Die Messung benötigt einen stabilen Referenzabgriff und einen definierten 50-Ω-Aufbau.
2. **S21** und **Through / OSL** wählen. Frequenz, Gain, Punktzahl und Mittelungen festlegen. Kalibrierung und Messungen gelten nur innerhalb der aktuellen Gerätesitzung. Eine Änderung der Erfassungseinstellungen, ein Quellenwechsel oder ein Empfangsfehler löscht sie.
3. Die Referenzebenen direkt verbinden. Unter **Abgleich → Through erfassen** den komplexen Durchgang des Aufbaus aufnehmen. Die Zahl der gültigen Rohwerte prüfen. Mit unverändertem Aufbau eine zweite Messung als Prüfling durchführen. Idealerweise liegen die korrigierten Werte nahe 0 dB und 0°.
4. Den Prüfling einsetzen und **Prüfling messen** wählen. Die lokale Durchgangskorrektur dividiert den komplexen Messwert durch den Through-Wert. Fehlanpassung und Übersprechen können verbleiben. Das Rohverhältnis allein ist kein kalibrierter S-Parameter.
5. Für **S12** die Messrichtung extern umkehren und separat abgleichen. Die Auswahl des Parameters in der App schaltet keine physische HF-Verbindung um.

Der reale Modus erfasst 500 kHz gleichzeitig bei 2 MS/s je Kanal. Der LO liegt 500 kHz unter der Messmitte. Ausgewertet werden +250 bis +750 kHz im Basisband. Je nach Raster entstehen 65, 129, 257 oder 513 Punkte. Ein durchstimmbarer interner Sender und ein automatischer Breitband-Sweep über mehrere Abstimmungen sind noch offen. Das 50-MHz-Fenster der Simulation ist ein Modellwert.

## Reflexion und Zweitorabgleich

Eine Reflexionsbrücke, Richtkoppler oder ein geeignetes Testset müssen einfallende und reflektierte Welle trennen. RX0 erfasst jeweils die Referenz, RX1 den ausgewählten Messzweig. Das Modell setzt reproduzierbare Pfade, ideale Standards und vernachlässigbare Isolationsterme voraus.

- Für den lokalen S11- oder S22-Abgleich am jeweiligen Port **Open**, **Short** und **Load** aufnehmen. Die Software bestimmt pro Frequenz Direktanteil, Quellanpassung und Reflexions-Tracking aus dem Dreifehlermodell.
- Für **SOLT** beide OSL-Sätze, beim verbundenen Through alle vier Pfade einschließlich beider Reflexionen und anschließend alle vier DUT-Pfade aufnehmen. Die Software rekonstruiert aus den beiden Anregungsrichtungen einfallende und auslaufende Wellen und löst die komplexe Zweitormatrix. Als fachliche Vergleichsgrundlage dient das [Fehlermodell von scikit-rf](https://scikit-rf.readthedocs.io/en/latest/_modules/skrf/calibration/calibration.html#SOLT).
- Ohne erfasste Standards bleibt die korrigierte Kurve leer. Fehlende, inkohärente oder singuläre Punkte erzeugen Lücken. Ein sehr gut angepasster Abschluss kann unter der Nachweisgrenze liegen. Das Modell kennt keine frequenzabhängigen Kalibrierkit-Daten oder separat gemessenen Isolationsterme.

## Signalverarbeitung und Daten

`src/device/radio.c` fordert beide Kanäle gemeinsam zu einer Gerätezeit an. Der tatsächliche erste Zeitstempel dient als Zeitbasis, siehe [UHD-Synchronisation](https://files.ettus.com/manual/page_sync.html). Die ersten 8192 Samples je Kanal werden verworfen. Ein verspäteter Start jenseits dieses Intervalls, ein ungültiges Paket, fehlender LO-Lock oder ein Zeitsprung beendet die Messung. Die Sitzung bleibt zwischen Aufnahmen offen.

`src/vna/measurement.cpp` summiert über 8 bis 128 FFT-Fenster. Die Hardware verwendet Hann, das exakt binzentrierte Simulationssignal ein Rechteckfenster. Aus Referenz A und Antwort B ergeben sich

```text
H  = Σ(B · conj(A)) / Σ|A|²
γ² = |Σ(B · conj(A))|² / (Σ|A|² · Σ|B|²)
```

Die Prüfgrenzen betragen −70 dBFS Referenz pro Bin und 0,80 Kohärenz. Sie sind Softwarevorgaben. Bei I oder Q ab 98 % des digitalen Vollbereichs bricht die Auswertung ab. `src/vna/network.cpp` entfaltet die Phase nur innerhalb zusammenhängender gültiger Bereiche. Die Gruppenlaufzeit folgt aus der negativen Phasensteigung über der Kreisfrequenz. Phasensprünge über 180° zwischen benachbarten Punkten sind mehrdeutig.

**CSV** enthält den ausgewählten Pfad, Quelle, Korrektur, Referenzebenen, komplexe Werte, Referenzpegel, Kohärenz und Gültigkeit. **Touchstone** exportiert vollständige SOLT-Messungen als `.s2p` in [Touchstone-1.0-Reihenfolge](https://ibis.org/touchstone_ver2.0/touchstone_ver2_0.pdf) S11, S21, S12, S22 in Hz mit Real- und Imaginärteil bei 50 Ω. Die Dateien kennzeichnen Simulationen ausdrücklich.

## Validierung und TX-Grenzen

Ein zusätzlicher Test berechnet die Messwerte eines asymmetrischen, nicht reziproken Zweitors unabhängig vom IQ-Simulator. Er prüft alle vier Pfade mit unterschiedlichen Fehlertermen, die Zurückweisung identischer Open- und Short-Messungen sowie den weiterhin gültigen lokalen Abgleich des anderen Ports. Die reale TX/RX-Synchronisation bleibt offen, bis der externe Messaufbau vorliegt.

```powershell
.\build.cmd
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools\fpga.ps1 -Task Vna
```

CTest vergleicht die vier SOLT-korrigierten Kurven mit dem Modell, testet Standards, Laufzeit, Referenzebenen, fehlende Referenz, inkohärente Daten und Übersteuerung. Der GUI-Test rendert alle Ansichten und prüft beide Exportformate. Mit den [Hardwarevariablen](architecture.md#reproduzierbare-tests) startet `.\build\vna_test.exe --hardware` drei reine RX-Aufnahmen.

Am 30.12.2026 betrug die gemessene Startabweichung 20,6875 µs, danach zweimal 3,0625 µs. Alle drei Zweikanalaufnahmen waren zeitlich durchgehend. Jeweils 0 von 257 Punkten erfüllten die Referenz- und Kohärenzprüfung. Diese Prüfung belegt den Empfang. Die absolute Phase und die Genauigkeit am Prüfling bleiben unbestätigt.

`fpga/rtl/vna_point.vhd` simuliert einen begrenzten Messimpuls bei Fs/4 und die synchrone komplexe Korrelation beider Eingänge. Der XSim-Test prüft Sperre beim Start, digitale Amplitudengrenze, fehlende Freigabe, Watchdog, Verbindungsabbruch, Übersteuerung, Moduswechsel, Zeitlimit und den bekannten Quotienten 0,5 − j0,25. Die digitale Grenze ist keine Angabe in dBm. Der Baustein hat keine Board- oder Pinzuordnung. Vor realem TX fehlen eine unabhängige Hardwareabschaltung, der überprüfte leitungsgebundene Messaufbau, die Pegelqualifizierung und die [Board-Freigabe](audit.md).
