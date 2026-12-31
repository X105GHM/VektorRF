# Phase 5 · ESP-NOW und WLAN

VectorRF wertet eigene Geräte und autorisierte Labornetze rein empfangend aus. Der Protokollanalysator nutzt den PC-Decoder und die unveränderten Referenz-Images. Er speichert beim Empfang keine Rohdaten auf der Festplatte.

## Einstieg

```powershell
.\VectorRF.cmd --protocol
```

Der Tab startet ohne laufenden Empfang. **Datei öffnen** lädt eigene Aufnahmen. Unter **Nutzdaten** eine Variable wählen, unter **Hex / ASCII** die Bytes des markierten Pakets prüfen. **Stopp** hält die Liste an. **Start** beginnt einen neuen Verlauf. Die Testpakete stammen ausschließlich aus dem separaten Testprogramm.

Der Typfilter **ESP-NOW** blendet Beacons aus. Das MAC-Feld sucht Teilzeichenfolgen in Sender und Empfänger, etwa `02:00:00:00:00:01`. Der Filter wirkt auf Anzeige, Diagramm, Kanalstatistik und Export. Bei verschiedenen Datenformaten je Sender filtern. **CSV** und **JSON** sichern die sichtbaren Paketdaten einschließlich Herkunft und Payload in Hex. JSON enthält auch die Spalte Details. Dateien können Geräteadressen und Messdaten enthalten.

## Eigener Aufbau

```powershell
.\VectorRF.cmd --protocol
```

1. Den bekannten WLAN-Kanal des Testgeräts von 1 bis 13 wählen, RX-Gain einstellen und **Start** drücken. Die App öffnet RX0 mit der Antennenauswahl RX2, 22 MS/s, sc8 und 8176 Byte pro USB-Frame. Das Profil gilt ausschließlich für diesen Decoder. Die Spektrumeinstellungen bleiben erhalten.
2. Unter **IQ-Analyse** die spektrale Verteilung und die normierten komplexen Differenzsymbole des letzten erkannten Frames prüfen. Eine Drehung kann auf Frequenzversatz hindeuten. Der Verlauf zeigt keine kalibrierte EVM. Die FFT hat 256 Bins und mittelt jeweils das erste Fenster eines Leseblocks exponentiell.
3. Die Fußzeile zeigt die ausgewertete Zeit, erkannte gültige PLCP-Header, Empfangslücken, verworfene Einträge und den Anteil vollständiger 256-Sample-Fenster über −45 dBFS. Dieser Schwellwert erfasst auch andere Signale. Empfänger-Gain und Rauschpegel beeinflussen das Ergebnis. Der Pegel aus IQ ist die mittlere digitale Leistung während der Nutzlast. dBm stammen bei importierten Messungen aus Radiotap.
4. Bei Empfangslücken den USB-Anschluss mit **USB-Test** im Spektrummodus prüfen. Der Demodulator verwirft angefangene Pakete bei Zeitstempelsprüngen und Überläufen. Er benötigt exakt 22 MS/s.

Die Tabelle enthält bis zu 4096 aktuelle Frames. Die Kopfzeile zählt gefilterte Einträge und insgesamt übernommene Frames. Die Rate ergibt sich aus den Zeitabständen zwischen dem ersten und letzten sichtbaren Frame. **Kanalstatistik** zählt nach beobachtetem Kanal. Live wird jeweils ein Kanal ausgewertet. Zeitangaben basieren auf der Gerätezeit, bei CF32 auf dem Dateianfang und bei PCAP auf Unix-Zeit.

## Offline-Analyse

**Datei öffnen** ist im angehaltenen Zustand verfügbar.

- Für `.cf32` den zur Aufnahme passenden Kanal wählen. Erwartet werden zwei aufeinanderfolgende Little-Endian-Float32-Werte I, Q bei 22 MS/s. Die Frequenz und Rate aus VectorRF-Dateinamen werden geprüft. Bei umbenannten Dateien ohne diese Angaben gilt die manuelle Einstellung.
- Klassisches [PCAP](https://www.ietf.org/archive/id/draft-ietf-opsawg-pcap-06.html) mit IEEE 802.11 (105) oder Radiotap (127) bis 64 MiB und 4096 passenden Frames wird unterstützt. Abgeschnittene Einzelpakete werden übersprungen. [Radiotap-Flags](https://www.radiotap.org/fields/Flags.html) kennzeichnen FCS und Empfangsfehler. Fehlt die Information, erkennt VectorRF eine gültige angehängte CRC automatisch. „–“ bedeutet ungeprüft. PCAPNG ist nicht implementiert.
- Bei fehlerhafter FCS bleiben die Nutzdaten leer. Unbekannte oder fragmentierte Nutzdaten werden nicht als ESP-NOW interpretiert.

## Eigene geschützte ESP-NOW-Pakete

Unter **ESP-NOW / LMK** die MAC-Adresse eines eigenen gekoppelten Peers und die vorhandene 16-Byte-LMK als 32 Hex-Zeichen eintragen. **Für diese Sitzung verwenden** prüft passende Unicast-Action-Frames im Verlauf und beim Empfang. **LMK entfernen** blendet die geschützten Nutzdaten wieder aus und löscht die aktive Schlüsselkopie. Eine aktivierte LMK bleibt beim Tabwechsel bis zum Entfernen oder Beenden von VectorRF im Speicher. Der Schlüssel wird weder in den Einstellungen noch in Exporten gespeichert. CSV und JSON lassen entschlüsselte Nutzdaten aus. Die LMK gehört nicht in Kommandozeilen oder Logdateien.

Das Modul unterstützt den CCMP-128-Aufbau für Management-Frames mit drei Adressen, einem 8-Byte-CCMP-Kopf und 8-Byte-Authentifizierungstag. [Espressif](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html) beschreibt die LMK je Peer. Die Bildung der authentifizierten Headerdaten und der Nonce folgt dem [CCMP-Managementformat](https://github.com/torvalds/linux/blob/master/net/mac80211/wpa.c). Die [OpenSSL-EVP-Schnittstelle für CCM](https://docs.openssl.org/3.5/man3/EVP_EncryptInit/#ccm-mode) prüft den Tag, bevor der ESP-NOW-Parser das Ergebnis erhält. „CCMP geprüft“ bestätigt die Authentifizierung des Frames, keine Aussage über seine Aktualität. Das Testprogramm verwendet einen unabhängigen AES-CCM-Testvektor und prüft auch einen manipulierten Tag. Die Validierung mit einer Aufnahme eines realen ESP32 steht aus.

## Eigene ESP-NOW-Strukturen

Im Reiter **Decoder** eine JSON-Liste angeben und **Übernehmen** drücken. Die App speichert die letzte gültige Definition im Benutzerprofil. **Beispiel laden** setzt den Editor zurück.

```json
[
  {"name":"Temperatur","type":"int16_t","offset":0,"scale":0.01,"bias":0,"unit":"°C"},
  {"name":"Spannung","type":"uint16_t","offset":2,"endian":"little","unit":"mV"},
  {"name":"Aktiv","type":"bits","offset":4,"bit":0,"width":1}
]
```

- Bis zu 64 eindeutig benannte Felder. `offset` beginnt beim ersten Byte der zusammengefügten Nutzdaten mit 0. Padding der Senderstruktur berücksichtigen.
- Unterstützt sind `int8_t`, `int16_t`, `int32_t`, `int64_t`, deren vorzeichenlose Varianten mit Präfix `u`, `float`, `double`, `bool` (ein Byte), `string` (UTF-8, feste Bytezahl `size`, bis zum ersten Nullbyte) und `bits`.
- `endian` ist `little` oder `big`. Bitfelder verwenden die kleinste passende Bytezahl. Nach Berücksichtigung der Bytefolge zählt `bit` ab dem niederwertigsten Bit von 0 bis 7. `bit + width` darf höchstens 64 sein.
- Numerische Felder verwenden `Rohwert × scale + bias`. Unskalierte Ganzzahlen behalten in der Textanzeige alle Stellen. Diagramm und Skalierung rechnen mit Double-Präzision. Das Diagramm zeigt die letzten 256 verfügbaren Zahlen in Paketfolge. Fehlende Bytes oder nicht endliche Zahlen erscheinen als „–“.

## Verarbeitung und Prüfungen

`src/protocols/dsss.cpp` implementiert die Schnittstelle `Decoder`. Der Empfangspfad nutzt Barker-Korrelation, Symbolsuche, differenzielle BPSK-Entscheidung, Descrambler, lange Präambel, PLCP-CRC16 und Taktkorrektur. Unterstützt wird **1 Mbit/s mit langer Präambel** gemäß [IEEE 802.11b, Abschnitt 18](https://pdos.csail.mit.edu/archive/decouto/papers/802.11b.pdf). Kurze Präambeln, DQPSK, CCK und OFDM bleiben offen. Die [Espressif-Dokumentation](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html) beschreibt Standardrate und Frame-Aufbau. `frame.cpp` prüft FCS, Vendor-Kennung, Typ, Version, Elementlängen und Fortsetzungsbits. Beacons liefern SSID und angebotene Datenraten.

```powershell
.\build.cmd
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools\fpga.ps1 -Task Dsss
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools\fpga.ps1 -Task DsssCore
```

CTest prüft unter anderem die CRC-Referenz aus dem Standard, verrauschte IQ-Testdaten mit Frequenzversatz, Paketgrenzen, ungültige Header, ESP-NOW v2 mit 1470 Byte bei ±40 ppm Abtastabweichung, Radiotap, Dateiformate, Nutzdatentypen, Filter und GUI. Das Bild liegt nach dem Test unter `build/protocol.png`. Mit den [Hardwarevariablen](architecture.md#reproduzierbare-tests) startet `.\build\protocol_test.exe --hardware` einen kurzen RX-Test auf Kanal 6. Er gibt ausschließlich Summen aus. Am 30.12.2026 wurden im ersten Lauf 66.289.664 Samples bei 22 MS/s ohne erkannte Lücke verarbeitet. Eine Referenzmessung mit einem eigenen ESP32 steht aus.

Mit der abschließenden PC-Version ergab ein zweiter Test 66.093.056 Samples ohne erkannte Lücke. Beide Läufe dauerten jeweils rund drei Sekunden.

## Stand der FPGA-Beschleunigung

`fpga/rtl/dsss_demod.vhd` korreliert je 22 komplexe sc16-Samples und entscheidet das Rohbit aus dem Skalarprodukt zweier aufeinanderfolgender Symbole. Der XSim-Test prüft Vorzeichen, Vollaussteuerung, gültige Datenzyklen, Neustart und Synchronisationsverlust. Zusätzlich vergleicht er 128 unmittelbar aufeinanderfolgende Symbole mit einem bitgenauen Referenzmodell.

Vivado 2025.2 hat den isolierten Kern für xc7a200tfbg484-2 mit 10 ns Taktperiode synthetisiert, platziert und geroutet. Er belegt 312 LUTs, 177 Register, zwei DSP48E1 und keinen Block-RAM. Alle 537 routbaren Netze sind verbunden. Die internen Zeitreserven betragen 0,970 ns für Setup und 0,221 ns für Hold. Die Berichte stehen unter `build-fpga/dsss-core/`.

Die externen Ports und der Taktanschluss haben in diesem Einzeltest keine Board-Zuordnung. Das Schnittstellentiming ist daher ungeprüft. Der Kern erwartet eine externe Symbolmarkierung. Die Übernahme in die Board-Pipeline einschließlich Synchronisation und USB-Transport ist offen. Es wurde kein Bitstream geladen.
