# VectorRF als Einzeldatei

Die [Vorabversion 0.1.0](https://github.com/X105GHM/VektorRF/releases/tag/v0.1.0) enthält je eine startbare Datei für Windows und Linux. Qt, UHD und die benötigten Laufzeitbibliotheken sind gebündelt. Die [lokale API](api.md) ist standardmäßig aus.

Zum Ausprobieren ohne Board die zugehörige Datei `FPGA-Testsignal.vrf` herunterladen. **VRF1 öffnen** wählen und die Eingangsrate auf 8 MS/s stellen. Die Datei enthält zehn simulierte Pakete der [VHDL-Testbench](phase2.md). Das erste zeigt einen Ton bei +570,3125 kHz mit etwa −6,02 dBFS. Der normale Start ohne eingerichtete Hardware meldet eine fehlende Seriennummer. Die Datei lässt sich trotzdem öffnen.

<a id="hardware"></a>
## Einzeldatei mit Board-Images

Für den aktuellen Quellstand mit `VECTORRF_PUBLIC_PACKAGE=ON` genügt beim Paketbau `python3 packaging/linux.py --with-board` oder `python packaging/windows.py --with-board`. Die drei geprüften Images aus `.local/` werden in die Einzeldatei unter `dist/standalone/` gepackt. Seriennummer und DSD-neo bleiben außen vor.

Ein einzelnes LibreSDR B220 Mini wird automatisch erkannt. Bei mehreren Geräten vor dem Start `VECTORRF_SERIAL` setzen. Eine vorhandene `board-serial.txt` bleibt verbindlich. Nach einem Gerätewechsel die Anwendung neu starten.

## Hardware für den Download v0.1.0 einrichten

Für den Empfang mit dem geprüften **LibreSDR B220 Mini** sind die passenden Geräte-Images separat erforderlich. Ein generisches B210-Image ist ungeeignet. Vor dem Anschluss [Board und Referenzdateien prüfen](audit.md) und die [Bitstream-Prüfsumme](board-fft.md#laden-und-wiederherstellen) vergleichen. Das Programm akzeptiert nur die geprüften Dateien.

1. VectorRF beenden. Im Benutzerprofil den folgenden Ordner anlegen. Unter Windows `%LOCALAPPDATA%\VectorRF\hardware` in die Adresszeile des Explorers eingeben. Unter Linux gilt `~/.config/VectorRF/hardware` oder `$XDG_CONFIG_HOME/VectorRF/hardware`.
2. In `board-serial.txt` nur die Seriennummer des eigenen, geprüften Boards eintragen. Zulässig sind 1 bis 40 ASCII-Buchstaben und Ziffern. Als einfache Textdatei speichern.
3. Die geprüften Dateien wie unten gezeigt ablegen. Bei einem vorhandenen privaten Entwicklungsaufbau entsprechen diese vier Dateien ihren Gegenstücken unter `.local/`.
4. Andere SDR-Anwendungen schließen, USB anschließen und VectorRF neu starten. Für eine erste Messung im folgenden Beispiel die zum Betriebssystem passende Befehlszeile verwenden.

```text
hardware/
├── board-serial.txt
├── fpga/
│   └── vectorrf_reduced.bin
└── reference/
    └── B220-Images/
        ├── usrp_b200_fw.hex
        └── usrp_b210_fpga.bin
```

Die App liest die Nummer einmal pro Start und prüft die Geräteidentität und die Image-Prüfsummen vor dem Empfang. Der FPGA wird flüchtig geladen. Für die optionalen [DSD-neo-Profile](voice.md) wird ein separat eingerichteter, geprüfter Decoder unter `hardware/digital/bin/` mit seinen Bibliotheken benötigt. Die analogen Profile und FreeDV funktionieren ohne diesen Zusatz.

## Windows x64

`VectorRF.exe` per Doppelklick öffnen oder in PowerShell mit einem Messbereich starten.

```powershell
.\VectorRF.exe --center 342.5MHz --span 35MHz
```

Der Starter entpackt die Laufzeitdateien in einen zufällig benannten Unterordner von `%LOCALAPPDATA%`, prüft die Dateiinhalte und startet die Anwendung. Beim normalen Beenden entfernt er den Ordner wieder. Nach einem erzwungenen Abbruch können Dateien zurückbleiben. Es gibt keinen Installationsassistenten, keine Änderung des systemweiten Suchpfads und keinen automatischen Treiberwechsel.

Die EXE ist unsigniert. Windows kann beim Download oder Start warnen. Für den Empfang muss bereits ein passender WinUSB-Treiber vorhanden sein. Auf dem geprüften Rechner ist der Ettus-Treiber eingerichtet.

## Linux x86-64

Das AppImage wurde unter Ubuntu 24.04 mit Qt 6.4 und UHD 4.6 für X11 bzw. XWayland gebaut. Voraussetzung ist ein kompatibles System mit glibc, OpenGL, ALSA und USB-Zugriff. Unter Linux die Datei nach dem Kopieren einmal ausführbar machen.

```bash
chmod +x VectorRF-x86_64.AppImage
./VectorRF-x86_64.AppImage --center 342.5MHz --span 35MHz
```

Ohne FUSE mit `./VectorRF-x86_64.AppImage --appimage-extract-and-run` starten. Für den Betrieb ohne Root-Rechte müssen die USB-Berechtigungen zum Board passen. Hinweise liefern die [UHD-Transportdokumentation](https://files.ettus.com/manual/page_transport.html) und die [AppImage-Dokumentation](https://docs.appimage.org/user-guide/troubleshooting/fuse.html).

## Einstellungen und Updates

Die Einzeldateien speichern `receiver.ini` über Qt im Benutzerprofil, typischerweise unter `%LOCALAPPDATA%\VectorRF` bzw. `~/.config/VectorRF`. Die Entwicklungsversion behält `.local/receiver.ini`. Vorhandene Presets werden nicht automatisch kopiert. Für ein Update die Anwendung schließen und die ausführbare Datei ersetzen.

## Öffentliche Pakete bauen

Der Schalter `VECTORRF_PUBLIC_PACKAGE` legt die optionale Geräteauswahl ins Benutzerprofil. Die Seriennummer wird immer zur Laufzeit ermittelt. Beide Paketwerkzeuge erwarten mit `--public` das separate Build-Verzeichnis und schreiben nach `dist/public/`. Die Lizenzarchive entstehen im jeweiligen Build-Verzeichnis. Die öffentlichen Pakete enthalten weder Board-Dateien noch DSD-neo.

Unter Windows die [Build-Umgebung](bedienung.md#build) in einer x64 Developer PowerShell einrichten. Für den Testlauf müssen die DLL- und Qt-Plugin-Pfade gesetzt sein.

```powershell
if (!$env:RADIO_LIB) { $env:RADIO_LIB = "$HOME\radioconda\Library" }
$env:PATH = "$env:RADIO_LIB\bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$env:RADIO_LIB\lib\qt6\plugins"
python -m pip install --target build/pack-python pefile==2024.8.26
cmake -S . -B build-public -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$env:RADIO_LIB" -DVECTORRF_PUBLIC_PACKAGE=ON
cmake --build build-public -j 6
ctest --test-dir build-public --output-on-failure
python packaging/windows.py --public
```

Unter Linux die [Ubuntu-Pakete](#linux) und die dort angegebene AppImage-Laufzeit bereitstellen.

```bash
cmake -S . -B build-linux-public -G Ninja -DCMAKE_BUILD_TYPE=Release -DVECTORRF_PUBLIC_PACKAGE=ON
cmake --build build-linux-public -j 6
ctest --test-dir build-linux-public --output-on-failure
python3 packaging/linux.py --public
```

### Release-Dateien zusammenstellen

Nach beiden Builds die [FPGA-Simulation](phase2.md) ausführen. Die [Lizenz der verwendeten AppImage-Laufzeit](https://raw.githubusercontent.com/AppImage/type2-runtime/fedfad5/LICENSE) unverändert unter `build-linux-public/AppImage-LICENSE` speichern. `python packaging/release.py` prüft die Testdatei und den Lizenztext, fasst die Lizenzarchive zusammen und schreibt die Prüfsummen nach `dist/public/`. Nur die beiden öffentlichen Programme, die Testdatei, das Lizenzarchiv und die Prüfsummen für den Release auswählen.

## Persönliche Pakete für das eigene Board

**Diese Builds privat halten.** Sie enthalten Board-Images und den lokalen Digitalfunk-Decoder. Die Ausgaben liegen direkt in `dist/`.

Für Live-Betrieb zuerst die [Gerätekonfiguration](bedienung.md#geraet) einrichten. Beide Builds benötigen die im Projekt lokal gesicherten Referenzdateien und den geprüften Bitstream. `packaging/assets.py` prüft die SHA-256-Werte. Bei Änderungen zuerst Kompatibilität und Prüfsummen in der Anwendung und im Paketbau abgleichen.

### Windows

Die im README genannten Build-Werkzeuge und den [geprüften Windows-Decoder](voice.md) bereitstellen. Zusätzlich für den Paketbau mit Python 3.12 ausführen.

```powershell
python -m pip install --target build/pack-python pefile==2024.8.26
.\build.cmd --portable
```

Nach erfolgreichem CTest-Lauf sammelt `packaging/windows.py` die importierten Bibliotheken für Hauptprogramm und Decoder getrennt. Das Dateiverzeichnis steht in `build/portable/manifest.txt`. Der native Starter in `packaging/windows.cpp` wird mit statischer MSVC-Laufzeit gebaut.

### Linux

Unter Ubuntu 24.04 werden diese Entwicklungspakete verwendet.

```bash
sudo apt install build-essential cmake ninja-build python3 qt6-base-dev qt6-qpa-plugins \
  libqt6opengl6-dev libfftw3-dev libuhd-dev libboost-dev libssl-dev libcodec2-dev \
  libasound2-dev ocl-icd-opencl-dev libxcb-cursor0 squashfs-tools
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j 6
ctest --test-dir build-linux --output-on-failure
python3 packaging/linux.py
```

Der Paketbau erwartet die archivierte [AppImage-Laufzeit](https://github.com/AppImage/type2-runtime/releases) unter `.local/runtime-x86_64` und das [DSD-neo-AppImage](https://github.com/arancormonk/dsd-neo/releases) unter `.local/dsd-neo-linux.AppImage`. Die beiden lokalen Dateien aufbewahren. Die Upstream-Builds können sich ändern. Die geprüften Hashes stehen in `packaging/linux.py` und `src/dsp/digital.cpp`.

<a id="quellen"></a>
## Quellen und Lizenzhinweise

Der [Release](https://github.com/X105GHM/VektorRF/releases/tag/v0.1.0) enthält die Quellarchive des zugehörigen Git-Tags und die Datei `ThirdParty.zip`. Darin liegen die Lizenzhinweise der eingebundenen Komponenten sowie die Paketlisten für die beiden Systeme.

- Unter Windows nennt `windows-packages.txt` die genauen conda-forge-Pakete und Quellarchive. Die Paketarchive enthalten unter `info/recipe` die Build-Anweisungen, Prüfsummen und Patches. Der verwendete Qt-Quellstand ist auch im [Qt-Archiv](https://download.qt.io/archive/qt/6.8/6.8.2/single/) verfügbar.
- Unter Linux enthält `linux-packages.txt` die Ubuntu-Quellpakete mit Version und Bezugsadresse. Die [AppImage-Laufzeit](https://github.com/AppImage/type2-runtime/tree/fedfad5) ist separat verfügbar.
- `SHA256SUMS.txt` enthält SHA-256 für die manuell hochgeladenen Dateien. Unter Windows mit `Get-FileHash .\VectorRF.exe` vergleichen. Unter Linux im Downloadordner `sha256sum --ignore-missing -c SHA256SUMS.txt` verwenden.

## Testumfang

Die Windows-Vorabversion wurde mit einem B220 Mini sowie mit fehlender und ungültiger Konfiguration geprüft. Die Linux-Prüfung unter Ubuntu 24.04 in WSL umfasst die automatisierten Tests und den Offline-Start unter virtuellem X11. USB-Empfang, physische Audioausgabe und der FUSE-Start auf nativer Linux-Hardware stehen noch aus.
