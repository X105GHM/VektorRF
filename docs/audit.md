# B220 Mini – Hardware- und Firmware-Audit

Stand 30.12.2026. Geprüft wurde der Empfang unter Windows mit Radioconda und Vivado. Der [Hardwarebericht](board-fft.md) ergänzt den Schaltplanabgleich und die Messungen mit der FPGA-FFT.

## Was belegt ist

- Windows meldet USB VID 2500, PID 0020, WinUSB, Ettus-Treiber 4.9.0.0. UHD 4.8.0.0 identifiziert das Gerät als LibreSDR_B220mini, B210-Profil, Revision 4 und Produkt 2. Die Probe meldet USB 3, FW 8.0, FPGA 16.0 und zwei erfolgreiche Register-Loopbacks.
- UHD stellt je zwei RX- und TX-Frontends bereit. Im früheren Empfangstestskript lieferten jetzt beide RX2-Eingänge simultan je eine Million veränderliche IQ-Werte bei 2437 MHz, 2 MS/s und 45 dB Gain. Beide LO-Locks waren gesetzt. TX und gleichzeitiger TX/RX wurden nicht getestet.
- Die RX-API nennt 50–6000 MHz, 0–76 dB und 0,2–56 MHz Filterbandbreite. VectorRF nutzt nominal 70–6000 MHz. Bei 8 MS/s meldete UHD einen automatisch gewählten 32-MHz-Mastertakt. Initialisierung und interne Kalibrierung bleiben bei UHD. Chiprevision, Filterfrequenzgang, absolute Genauigkeit und Antennenbeschriftungen sind extern zu prüfen.
- Der lokale Bitstream schreibt die ID 0x03636093 bei Offset 0x80. Sie passt zum XC7A200T laut lokalem Vivado-2025.2-BSDL. Das identifiziert das Bitstreamziel. JTAG-Auslesen und optische Chipprüfung stehen aus. Der Abgleich mit miniRev0 liegt vor. Laut [AMD DS180, Tabelle 2](https://docs.amd.com/api/khub/documents/2LByHkO~nSZXcei2D55fTg/content#page=3) stehen insgesamt 33.650 Slices, 740 DSP-Slices und 365 RAM-Blöcke à 36 Kbit zur Verfügung. Die [Ressourcenberichte](phase2.md) gelten für die externe Vorlage und die eigene Erweiterung. Die Belegung des ursprünglichen Laufzeit-Images bleibt unbekannt.

## Durchsatz

**VectorRF mit laufender FFT** erreichte am 29.12.2026 bei sc8 und 8176 Byte pro Block 40 MS/s über 60,02 Sekunden. Gemessen wurden 80,0 MB/s ohne gemeldete Überläufe oder fehlende Samples. Die nächste angebotene Stufe 48 MS/s verlor Daten. Zwischenwerte wurden nicht geprüft. Beim 16-Bit-Autoprofil erreichten 20 MS/s denselben Durchsatz im 3-s-Lauf. Der separate 60-s-Test mit UHD zeigte bei dieser Rate Verluste.

Die [37 Ergebnisse der Dialogtests](usb-app.csv) gelten für Kanal 0 am RX2-Eingang, 2437 MHz, 28 dB Gain und 4096-Punkte-FFT. Der automatische Test lief mit dem Qt-Offscreen-Backend. Die Anzeige unter Desktoplast kann andere Grenzen haben. `frame_bytes=0` steht für UHD Auto. Stufen mit Verlusten endeten beim ersten fehlerhaften Status. Die Werte solcher Kurzläufe sind keine stabilen Durchsatzmessungen. UHD warnte bei 61,44 MS/s vor der analogen Filtergrenze von 56 MHz.

[Messreihe](rx.csv) mit dem UHD-Werkzeug benchmark_rate, 256 RX-Frames, sc16 über USB und fc32 im PC. Ein komplexes Sample belegt 4 Byte auf dem Transport. MB/s sind dezimale IQ-Nutzdaten ohne Protokoll-Overhead. Die Spalte sc16_MB_s ist der Sollwert. Die Zähler stammen aus UHD. Bei mehreren Kanälen sind die Zähler aggregiert.

| RX | MS/s je Kanal | Soll MB/s | Dauer | Überläufe | Fehlende Samples |
|---|---:|---:|---:|---:|---:|
| 1 | 8 | 32 | 60 s | 0 | 0 |
| 1 | 16 | 64 | 60 s | 0 | 0 |
| 1 | 20 | 80 | 60 s | 3 | 260264 |
| 1 | 20 | 80 | 10 s | 0 | 0 |
| 1 | 22 | 88 | 10 s | 351 | 31498655 |
| 2 | 10 | 80 | 10 s | 0 | 0 |
| 2 | 12 | 96 | 10 s | 335 | 91117655 |

Die 60-s-Läufe lieferten 480005950, 960008403 und 1199751682 Samples. Bei 16 MS/s entspricht das rund 64 MB/s. Die Ergebnisse begrenzen die Aussage auf den jeweiligen Test. Die Ursache der Verluste lässt sich aus diesen Daten allein nicht dem Kabel, dem Host oder dem SDR zuweisen.

Bei 20 MS/s mit 8 Bit pro Komponente meldete UHD bei 8176 Byte pro Block keine Überläufe, bei 16 360 Byte dagegen 2076. In SDRangel waren es nach 60 s 0 bzw. 25 350 Überläufe. Bei 16 Bit standen dort 5 bzw. 4. Daher bietet die App sc8 mit 8176 Byte an. sc8 halbiert die Transportdaten und hat eine gröbere Quantisierung. Beim Vergleich Rate, Testdauer, Kanal, Format, Blockgröße, FFT und Rechnerlast konstant halten.

## HDL-Referenz und Grenzen

Das geprüfte [LibreSDR-Projekt von B. Kerler](https://github.com/bkerler/LibreSDR_UHD_B220_Mini_FPGA/tree/9e5c301e6677b429a8217c9c0c3d12abd91826ff) verwendet xc7a200tfbg484-2, ein AD936x-Interface, FX3 Slave FIFO, 32 Bit GPIF und nominell 100 MHz Bustakt aus einer 40-MHz-Quelle. Seine b210.xdc nennt J20 für CAT_DCLK_P mit 12,5 ns Constraint und C2 für GPIF_D[0]. Das Verilog-DDC enthält CORDIC, CIC und Halbbandstufen. Sein FPGA-Binary weicht vom vorhandenen Image ab. Die Pinbelegung wurde gegen miniRev0 geprüft. Der erste flüchtige RX-Test verwendete 32 MHz Mastertakt. Der [aktuelle Test](board-fft.md) umfasst bis zu 40 MHz und dynamische Taktwechsel. Die Ergebnisse gelten für dieses Gerät und den geprüften Bitstream. Die vollständige Prüfung der Taktübergänge und der externen Synchronisation bleibt offen.

Als weitere Vergleichsquellen dienen die [Ettus B2xx-Dokumentation](https://files.ettus.com/manual/page_usrp_b200.html), [UHD 4.8](https://github.com/EttusResearch/uhd/tree/v4.8.0.0) und [Analog Devices HDL](https://github.com/analogdevicesinc/hdl). Die MIT-Lizenz im Referenzprojekt ersetzt keine individuellen Datei-Lizenzen. Beispielsweise nennt ddc_chain.v LGPL-3.0-or-later. [Phase 2](phase2.md) verwendet die externe HDL-Vorlage samt XDC nur in separaten Arbeitskopien unter `build-fpga`. Die Simulation prüft auch deren RX-Steuerung und Framer. Vor Weitergabe die Lizenzpflichten von HDL, IP, UHD, FFTW, Qt und Images prüfen.

## Referenzdateien und Rückkehr zum Ausgangszustand

Die Referenz liegt lokal unter `.local/reference/B220-Images`, das Prüfprotokoll in `.local/reference/SHA256SUMS`. Als Quelle dokumentiert ist [diese Community-Datei](https://github.com/NustyFrozen/LibreSDR-UHD-B220-Mini/blob/dadb9226d9db4e9ef284595a03c0e0d0890b79dc/windows/usrp_b210_fpga.bin). Der Dateiname entspricht dem UHD-Profil. Kein generisches B210-Image einsetzen.

```text
365A70342FA79AB766C4DF7F78713055F0EEBCD1C68588B806A19DBBF97D0B48  usrp_b200_bl.img
CC8E4BC968D91D1A67C63871CE5B2C1613C49676FE363BF2F6E336059899AE5C  usrp_b200_fw.hex
7322A2A9052520C8A50646E773BD7359E683CC9BDCF159EE9068753751246CE5  usrp_b210_fpga.bin
```

1. Anwendung schließen, USB trennen, wieder anschließen. Mit `Get-FileHash .local\reference\B220-Images\*` die SHA-256-Werte vergleichen. Bei Bedarf die unveränderten Originaldateien in das Referenzverzeichnis kopieren.
2. VectorRF mit dem gesicherten Satz starten. Die App verifiziert HEX und FPGA vor dem Hardwarezugriff. UHD lädt die Laufzeitdateien bei Bedarf flüchtig.
3. Dies sichert die Host-Dateien. Es gibt keinen EEPROM-Dump und keinen validierten Wiederherstellungsweg für beschädigten Bootloader oder persistenten Flash. Kein Flashvorgang, keine Änderung der Seriennummer und keine TX-Freigabe. Vor dem ersten Flash sind ein erprobter Wiederherstellungsweg und ausdrückliche Freigabe erforderlich.
