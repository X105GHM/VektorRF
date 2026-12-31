# Sprechfunk empfangen

1. Im Spektrum die Kanalmitte mit M1 markieren und **M1 → Center** drücken. Bei Einseitenband die Trägerfrequenz einstellen. Für Audio einen Live-Span bis 16 MHz wählen.
2. Unter **F8 DEMOD** das Profil auswählen. **Kanalfilter → Auto** setzt die unten angegebene Breite. Die farbige Fläche im Spektrum zeigt den Durchlassbereich. Ein zu enger Filter kann die digitale Synchronisation verhindern.
3. Mit niedriger Lautstärke beginnen. Die Rauschsperre zunächst öffnen, dann die Schwelle knapp über den Pegel des freien Kanals setzen. Der zusätzliche Sprachfilter begrenzt den Ton auf 300 Hz bis 3,4 kHz.

## Profile und Startparameter

`VectorRF.cmd --center 145.5MHz --span 200kHz --demod nfm` startet mit stummgeschalteter Ausgabe. `off` deaktiviert die Demodulation.

| Profil | Wert für `--demod` | Auto in kHz |
| --- | --- | --- |
| AM, FM schmal, FM breit, PM | `am`, `nfm`, `wfm`, `pm` | 12 / 17 / 192 / 17 |
| Flugfunk AM, PMR446 FM, Seefunk FM | `air`, `pmr`, `marine` | 8,33 / 12,5 / 25 |
| Oberes und unteres Seitenband | `usb`, `lsb` | 2,7 |
| DMR, D-STAR | `dmr`, `dstar` | 12,5 / 6,25 |
| NXDN48, NXDN96 | `nxdn48`, `nxdn96` | 6,25 / 12,5 |
| P25 Phase 1 und 2 | `p25`, `p25p2` | 12,5 |
| M17, TETRA | `m17`, `tetra` | 12,5 / 25 |
| FreeDV 1600 und 700D auf USB | `freedv1600`, `freedv700d` | 2,7 |

VectorRF empfängt einen fest eingestellten, unverschlüsselten Sprachkanal. Es folgt keinen Kanalwechseln eines Bündelfunknetzes. Bei DMR und P25 Phase 2 werden die Zeitschlitze auf Mono gemischt. Phase 2 benötigt Netzparameter aus dem Signal. Die Audioausgabe erfolgt mit 48 kHz über den Windows-Standardausgang.

## Lokale Decoder und Tests

Die CPU filtert die IQ-Daten vor der Demodulation. FreeDV nutzt die [Codec2-Schnittstelle](https://github.com/drowe67/codec2/blob/main/src/freedv_api.c) aus Radioconda. Der Build benötigt Codec2 und Qt 6 Network. Die übrigen digitalen Profile geben den gefilterten Kanal über [IQ-TCP](https://github.com/arancormonk/dsd-neo/blob/main/docs/iq-capture-replay.md#raw-iq-over-the-network) auf 127.0.0.1 an DSD-neo weiter. Der lokale Prozess gibt PCM über die Standardausgabe zurück.

Das geprüfte Windows-Archiv `.local/dsd-neo-msvc-x86_64-native-nightly.zip` (Build `2680821`) separat sichern. Der Nightly-Download kann sich ändern. `.\tools\install-voice.ps1` prüft die SHA-256-Werte und stellt den Decoder in `.local/digital` wieder her. Für ein extern gesichertes Archiv `-Archive` mit Dateipfad angeben.

`build.cmd` prüft Kanaltrennung, Seitenbänder und beide FreeDV-Modi im Rundlauf. Liegen der Decoder und die [IQ-Testdaten](https://github.com/arancormonk/dsd-neo/tree/6d1dc6d2d46e32df9bb7cf163f0384ccedbabd51/tests/fixtures/iq) unter `.local/dsd-neo/tests/fixtures/iq` vor, prüft CTest zusätzlich die PCM-Ausgabe für DMR, D-STAR, beide NXDN-Modi, P25 Phase 1, M17 und TETRA DMO. Diese Tests bewerten keine Sprachqualität. Für P25 Phase 2 fehlt ein Sprachtestsignal.
