# VectorRF als Einzeldatei

Nach dem Paketbau liegt in `dist/` eine startbare Datei für die jeweilige Plattform. Diese Dateien sind im Quellpaket nicht enthalten. Qt, UHD, die geprüften Board-Dateien und der jeweilige Digitalfunk-Decoder sind enthalten. Kopiere keine privaten Einstellungen, Schlüssel oder Aufnahmen mit. Die [lokale API](api.md) ist eingebaut und standardmäßig aus. Der Python-Client und die MCP-Brücke sind separate, optionale Werkzeuge.

## Windows x64

`VectorRF.exe` per Doppelklick öffnen oder in PowerShell mit einem Messbereich starten.

```powershell
.\dist\VectorRF.exe --center 342.5MHz --span 35MHz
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

## Gerät und Einstellungen

Der Hardwarezugriff prüft die konfigurierte Seriennummer, die Geräteidentität und die Image-Prüfsummen. Die Seriennummer aus `.local/board-serial.txt` ist im Programm enthalten. Einen persönlichen Build daher privat halten. Eine Installation auf einem anderen PC schaltet weitere SDR-Modelle nicht frei. Der FPGA wird flüchtig geladen.

Die Einzeldateien speichern `receiver.ini` über Qt im Benutzerprofil, typischerweise unter `%LOCALAPPDATA%\VectorRF` bzw. `~/.config/VectorRF`. Die Entwicklungsversion behält `.local/receiver.ini`. Vorhandene Presets werden nicht automatisch kopiert. Für ein Update die Anwendung schließen und die ausführbare Datei ersetzen.

## Pakete neu bauen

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

## Testumfang

Windows wurde mit dem realen B220 Mini und ohne Radioconda im Suchpfad getestet. Unter Linux wurden die Oberfläche unter virtuellem X11, der API-Zugriff und sieben IQ-Testaufnahmen mit dem verpackten Decoder geprüft. Für USB-Empfang, physische Audioausgabe, OpenCL und den regulären FUSE-Start steht der Test auf nativer Linux-Hardware aus.

Beide Dateien sind lokale Testbuilds. Vor einer öffentlichen Weitergabe die Hinweise im [Hardware-Audit](audit.md), die mitgelieferten Lizenztexte, die Quellenbereitstellung für Drittkomponenten und die Weitergaberechte an den Board-Dateien prüfen.
