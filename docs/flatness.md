# Randausgleich am B220 Mini

Unter **F4 BW → Randausgleich** lässt sich der Frequenzgang an den Bandgrenzen behandeln. P1 bis P4 speichern die Auswahl.

| Einstellung | Verhalten |
| --- | --- |
| Auto | Standard. Im Live-Betrieb korrigiert eine feste, am Gerät ermittelte Kurve die äußeren FFT-Punkte. Der Fuß des Spektrums zeigt die maximale Anhebung im Sichtbereich. |
| Aus | Unveränderte FFT-Pegel zum Vergleich. Bei Sweeps bleiben die üblichen Schutzabstände erhalten. |
| Schutzband | Bei mehr als 800 Punkten werden zeitversetzte, überlappende Empfangsfenster verwendet. Die äußeren 112 Bins je Seite und die DC-Umgebung bleiben dabei frei. Bei 1024 Punkten werden drei Abstimmungen benötigt. |

**Live** wechselt von Schutzband zurück auf Auto. Für kurze Impulse, Audio, IQ-Aufnahme oder Trigger ist die simultane Messung vorzuziehen. Ein Sweep kann Impulse zwischen den Abstimmungen verpassen. Bei Audio und IQ verwendet die App den Live-Pfad. Zum Ändern der Einstellung zuerst eine laufende Aufnahme oder den scharfen Trigger beenden.

## Signalweg

Die FFT mit 1024 Punkten läuft weiterhin auf dem FPGA. Wenn der Takt es zulässt, arbeitet der Empfang vor der digitalen Dezimation mit mindestens doppelter Rate. Die Taktwiederverwendung hält diese Reserve ein. Beim digitalen Zoom stimmt die App den LO neu ab, wenn der neue Ausschnitt in den Randbereich des bisherigen Empfangsfensters reichen würde. Bei 35 oder 40 MHz Live-Span erlaubt das Taktlimit von 40 MHz keine Verdopplung. Der Binabstand bleibt bei 35 MHz genau 34.179,6875 Hz.

Für Auto wählt der PC einmal je Abstimmung die Kurve für den tatsächlichen DDC-Teiler und den zusätzlichen FIR-Filter aus. Stützstellen im Abstand von acht Bins werden in dB linear interpoliert. Der Faktor `10^(Korrektur_dB/10)` wird beim Übernehmen der linearen Leistung angewendet. Kanalintegration, Trigger, Persistenz, Detektoren, Marker, Wasserfall und API verwenden damit dieselben Pegel. Die originalen IQ-Samples, Audio und VNA bleiben unverändert. Einpunktabgleiche für dBm werden für korrigierte Ansichten getrennt gespeichert. Die Korrektur erhöht auch den Rauschpegel. Sie verbessert weder das Signal-Rausch-Verhältnis noch repariert sie Übersteuerung oder Aliasing.

## Messgrundlage

RX0 / RX2, 28 dB Gain, Hann, 32 MHz Takt, Peak ×8. Das Werkzeug `build/flatness_rx.exe --hardware` ermittelt bei geschlossener App den relativen Verlauf des empfangenen Rauschbodens an neun Mittenfrequenzen zwischen 220 und 4730 MHz. Es verwirft nach jeder Abstimmung das erste Paket, mittelt die linearen Leistungen und vergleicht beide Bandseiten mit dem Bereich 112 bis 175 Bins vom Rand. Die Mediane über die Abstimmungen stehen in [flatness-rx.csv](flatness-rx.csv).

Kurven bilden die Gruppen DDC 1, 2–4, 8–64, 128–512 sowie FIR /2. Der Median je Stützstelle wird zum Inneren monoton begrenzt und bei 112 Bins auf null gesetzt. Die maximale Anhebung beträgt 4,43 dB. Im Betrieb wird die Kurve weder aus einzelnen Empfangssignalen noch aus der gerade angezeigten Kurve abgeleitet.

**Grenze der Messung** Die Kurven schätzen den relativen Randabfall. Eine metrologische Kalibrierung der Trägeramplitude braucht eine bekannte Quelle und einen separaten Frequenzgangtest. Andere Eingangspegel, Empfangsfrequenzen, Fenster oder Takte können abweichen.

## Unabhängiger Empfangsvergleich

Messung am 31.12.2026 auf demselben Board mit anderen Mittenfrequenzen. Je Bin wurde der Median aus 24 Live-Kurven mit RMS-Detektor bzw. sieben vollständigen Sweeps mit Peak-Detektor gebildet. Die Tabelle nennt die Differenz in dB zwischen dem Median der äußersten 16 Bins beider Seiten und der inneren Referenzzone. Die zeitversetzte Messung und wechselnde Funksignale beeinflussen das Ergebnis. Alle Messungen behielten 1024 Punkte und denselben Binabstand.

| Center in MHz | Span in MHz | Aus | Auto | Schutzband |
| ---: | ---: | ---: | ---: | ---: |
| 342,5 | 35 | -3,51 | +0,34 | -0,10 |
| 342,5 | 17,5 | -2,87 | +0,05 | -0,45 |
| 342,5 | 8,75 | -2,13 | +0,91 | +0,14 |
| 342,5 | 2 | -3,19 | +0,18 | -0,22 |
| 342,5 | 0,2 | -3,21 | +0,13 | -0,25 |
| 2400 | 40 | -3,70 | +0,09 | -0,79 |
| 2400 | 20 | -2,89 | 0,00 | -0,07 |
| 2400 | 5 | -3,62 | -0,29 | -0,50 |
| 2400 | 1 | -3,36 | -0,11 | -0,31 |
| 2400 | 0,125 | -3,56 | -0,36 | -1,28 |

## Gegenprobe mit einem empfangenen UKW-Signal

Bei 101,0 MHz wurden in der portablen Windows-Version dieselben 29 Bins um den Kanal summiert. Messparameter waren 8,192 MHz Span, 8 kHz Binabstand, 20 dB Gain, Hann und RMS. Die Mittenfrequenz wurde so versetzt, dass der Kanal bei ±180 Bins als innere Referenz und bei ±490 Bins als Randmessung lag. Die Auswertung nutzt Mediane aus wiederholten Abstimmungen mit je 20 Kurven.

| Position des Kanals | Aus | Auto |
| --- | ---: | ---: |
| Linker Rand relativ zur inneren Referenz | −1,99 dB | −0,01 dB |
| Rechter Rand relativ zur inneren Referenz | −2,19 dB | −1,18 dB |

Das Signal wurde über die Antenne zeitlich nacheinander empfangen. Die verbleibende Asymmetrie kann mit einer symmetrischen Kurve nur teilweise erfasst werden. Die Werte sind keine garantierten Fehlergrenzen.
