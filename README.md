# VektorRF

Native HF-Messsoftware für den **LibreSDR B220 Mini** unter Windows und Linux. Der FPGA berechnet das Spektrum. Die Qt-Oberfläche zeigt Messkurven, Marker und bis zu 30 Sekunden Wasserfall in einem Fenster. Der Sender bleibt gesperrt.

[Download v0.1.0](https://github.com/X105GHM/VektorRF/releases/tag/v0.1.0) · [Bedienungsanleitung](docs/bedienung.md) · [Hardware einrichten](docs/portable.md#hardware) · [Lokale API](docs/api.md) · [FPGA und Messwerte](docs/board-fft.md)

![Live-Spektrum am B220 Mini mit Max Hold, Persistenz und Wasserfall von 2420 bis 2460 MHz](docs/images/spitzen.png)

*Empfang bei 2,44 GHz mit 40 MHz Span. Gelb zeigt den aktuellen Pegel, Violett die bisher angezeigten Spitzen. Die horizontalen Streifen im Wasserfall zeigen kurze Aussendungen.*

## Vorab-Release 0.1.0

[Windows x64](https://github.com/X105GHM/VektorRF/releases/download/v0.1.0/VectorRF.exe) · [Linux x86-64](https://github.com/X105GHM/VektorRF/releases/download/v0.1.0/VectorRF-x86_64.AppImage) · [VRF1-Testdatei](https://github.com/X105GHM/VektorRF/releases/download/v0.1.0/FPGA-Testsignal.vrf)

Der aktuelle Quellstand erkennt ein einzelnes LibreSDR B220 Mini automatisch. [Lokale Einzeldateien mit Board-Images bauen](docs/portable.md#einzeldatei-mit-board-images).

**Für v0.1.0 sind separate Board-Dateien erforderlich.** Die öffentlichen Downloads enthalten keine Seriennummer, Firmware, FPGA-Bitstreams oder DSD-neo. Die [Einrichtung im Benutzerprofil](docs/portable.md#hardware) erfordert keinen neuen Build. Ohne Board die simulierte Testdatei über **VRF1 öffnen** laden und die Eingangsrate auf **8 MS/s** setzen.

## Messfunktionen

| Ansicht | Einsatz und Grenzen |
| --- | --- |
| [Spektrum](docs/phase3.md) | 1024-Punkte-FFT auf dem FPGA, bis 40 MHz simultan. Größere Bereiche bis zum vollständigen Sweep von 70 MHz bis 6 GHz werden zeitversetzt gemessen. |
| [Trigger und IQ](docs/reception.md) | Frequenzmaske mit Vor- und Nachlauf, kurze IQ-Ausschnitte oder fortlaufend CF32 mit JSON-Metadaten. |
| [Demodulation](docs/voice.md) | AM, FM, PM, Seitenbänder und digitale Sprachprofile mit Kanalfilter und Rauschsperre. Für einige Profile ist DSD-neo erforderlich. |
| [Funkimpulse](docs/reception.md) | OOK-Pulszeiten, Wiederholungen und mögliche PWM- oder PPM-Bitfolgen eigener Geräte. |
| [ESP-NOW / WLAN](docs/phase5.md) | Paketliste, Nutzdaten und eigene Felddefinitionen. Live mit 1 Mbit/s und langer Präambel, offline auch aus PCAP. |
| [VNA](docs/phase4.md) | Zwei Empfangskanäle für eine externe Quelle. Die Validierung eines kalibrierten realen Zweitors steht noch aus. |

| FM-Empfang mit Kanalfilter | S21 und Phase im Testprogramm |
| --- | --- |
| [![Breitband-FM bei 101 MHz, stummgeschaltet](docs/images/demod.png)](docs/images/demod.png) | [![Simulierter Durchgang eines Zweitors](docs/images/vna.png)](docs/images/vna.png) |
| B220 Mini · Live-Empfang | Simulation · keine Hardwaremessung |

## Aus dem Quellcode starten

Das Repository heißt `VektorRF`. Die Anwendung und ihre Startdateien heißen `VectorRF`.

**Ohne SDR** lassen sich die Anwendung bauen, die Tests ausführen und gespeicherte FPGA-Spektren öffnen. Für Live-Empfang braucht der Build zusätzlich die [lokale Board-Konfiguration](docs/bedienung.md#geraet). Firmware, Bitstreams, Seriennummer und fertige Programme sind im Quellpaket nicht enthalten.

Unter Windows werden MSVC x64, CMake ab 3.24, Ninja, Qt ab 6.4, UHD mit passenden Boost-Headern, FFTW3f, Codec2, OpenCL und OpenSSL 3 benötigt. [Build und erster Start](docs/bedienung.md#build) beschreiben die Pfade und den Linux-Build.

```powershell
.\build.cmd
.\VectorRF.cmd --center 2440MHz --span 40MHz
```

Der erste Befehl baut die Release-Version und führt CTest ohne Board aus. Der zweite startet eine Live-Messung mit eingerichtetem B220 Mini. Ohne Parameter beginnt VectorRF mit einem vollständigen Sweep. Für die Einzeldateien unter Windows und Linux gibt es eine [Bauanleitung für EXE und AppImage](docs/portable.md).

## Messdaten auslesen

Im Spektrum oben rechts **API · Lesen** wählen und im Projektordner ausführen.

```powershell
python tools/vectorrf.py peaks --limit 5
```

Der Client nutzt die Python-Standardbibliothek. Die Schnittstelle ist beim Start ausgeschaltet. **API · Steuern** erlaubt auch Änderungen am Spektrumanalysator. Beispiele für JSON und MCP stehen in der [API-Dokumentation](docs/api.md).

## Entwicklung

- [Datenpfad und Tests](docs/architecture.md) beschreiben das Zusammenspiel von `src/device`, `src/transport`, `src/spectrum` und `src/gui`.
- [FPGA-Simulation](docs/phase2.md) erklärt die VHDL-Testbenches unter `fpga/testbench` und den Vergleich mit NumPy.
- [Hardware-Audit](docs/audit.md), [Randausgleich](docs/flatness.md) und [Ressourcenmessungen](docs/ressourcen.md) dokumentieren den geprüften Aufbau und seine Grenzen.

C und C++ verwenden vier Leerzeichen, Allman-Klammern und 140 Zeichen als Richtwert. `python tools/format_cpp.py` ruft clang-format 20 auf und richtet Präprozessorblöcke am umgebenden Code aus. Mit `--check` lassen sich Abweichungen ohne Schreibzugriff prüfen.

Python-Dateien mit `ruff format tools tests benchmarks packaging fpga` formatieren und mit `ruff check tools tests benchmarks packaging fpga` prüfen.

## Lizenz

Der eigene Quellcode von VectorRF steht unter der [GNU General Public License](LICENSE), Version 3 oder jeder späteren Version (`GPL-3.0-or-later`). Für Komponenten anderer Autoren gelten die jeweiligen Lizenztexte. Die [Quellen und Lizenzhinweise der Release-Pakete](docs/portable.md#quellen) sind separat aufgeführt.
