# VectorRF mit KI und anderen Programmen verwenden

## Schnellstart

VectorRF starten und im Tab **Spektrum** oben rechts **API · Lesen** wählen. Dann im Projektordner ausführen.

```powershell
python tools/vectorrf.py status
python tools/vectorrf.py peaks --limit 5
python tools/vectorrf.py spectrum --offset 480 --count 64
python tools/vectorrf.py peaks --watch 0.5
```

Der Python-Client braucht nur die Standardbibliothek. `--watch` schreibt pro Abfrage eine JSON-Zeile. Strg+C beendet die Abfrage. Für das vollständige Spektrum `spectrum` ohne Optionen verwenden.

**API · Steuern** gibt zusätzlich Start, Stopp und Einstellungen frei. Die Änderungen sind im selben Fenster sichtbar.

```powershell
python tools/vectorrf.py configure --center-hz 342500000 --span-hz 35000000 --gain-db 28 --points 0
python tools/vectorrf.py stop
python tools/vectorrf.py start
```

**API · Aus** schließt die Verbindungen und ist der Standard bei jedem normalen Start. Mit `.\VectorRF.cmd --live --api read` oder `--api control` lässt sich der Zugriff beim Start wählen.

Die Freigabe über [Qt UserAccessOption](https://doc.qt.io/qt-6/qlocalserver.html#SocketOption-enum) gilt für Programme des Benutzerkontos. Es gibt keine Freigabe pro Anwendung und keinen TCP-Port. Nur vertrauenswürdigen Programmen Steuerzugriff geben. Während REC, scharfem Trigger, IQ-Aufnahme oder einem modalen Dialog sind Steuerbefehle gesperrt. Außerhalb des Spektrum-Tabs ist nur `status` verfügbar. Die API enthält keine Sende-, Datei- oder Schlüsselbefehle.

## KI per MCP anbinden

Die Brücke verwendet das [MCP Python SDK](https://github.com/modelcontextprotocol/python-sdk/blob/v1.x/README.md) über die Standardein- und -ausgabe. Der KI-Client startet den Prozess. Für eine neue Installation mit Python 3.12 einmal ausführen.

```powershell
python -m venv .local/mcp
.local/mcp/Scripts/python.exe -m pip install -r tools/requirements-mcp.txt
```

Bei Clients mit `mcpServers` diesen Eintrag mit absoluten Pfaden in die vorhandene Konfiguration übernehmen. Bei anderen Clients Programm und Argumente separat eintragen.

```json
{
  "mcpServers": {
    "vectorrf": {
      "command": "C:/Pfad/VektorRF/.local/mcp/Scripts/python.exe",
      "args": ["C:/Pfad/VektorRF/tools/vectorrf_mcp.py"]
    }
  }
}
```

- `receiver_status` liest Messzustand, Zugriff und Einstellungen.
- `strongest_peaks` liefert lokale Maxima in Hz und dBFS.
- `spectrum_bins` liefert ab `offset` bis zu 512 unveränderte Messpunkte. Standard sind 128.
- Für `configure_receiver`, `start_receiver` und `stop_receiver` zusätzlich `"--control"` als zweites Element in `args` ergänzen, den MCP-Server neu starten und in VectorRF **API · Steuern** wählen.

Beispiel für eine Anfrage an die KI „Lies die fünf stärksten Peaks aus und gib Frequenz und Pegel als Tabelle an.“ Bei einem Cloud-Modell können die abgerufenen Messwerte über den KI-Client an dessen Anbieter gelangen.

## Messungen mit Python automatisieren

```python
from tools.vectorrf import Client

rx = Client()
state = rx.call("configure", center_hz=2_400_000_000, span_hz=40_000_000, points=0)
frame = rx.wait_frame(state["run_id"], timeout=30)
i = max(range(frame["points"]), key=frame["dbfs"].__getitem__)
print(frame["first_bin_hz"] + i * frame["bin_hz"], "Hz", frame["dbfs"][i], "dBFS")
```

`configure` übernimmt die angegebenen Einstellungen zusammen und startet die Messung. Die Antwort bestätigt die Annahme. Erst `ready=true` kennzeichnet eine vollständige Kurve. `wait_frame` prüft die Messungsnummer `run_id` und meldet zwischenzeitliche Änderungen oder Gerätefehler. Nach `stop` kann die letzte vollständige Kurve bei `running=false` lesbar bleiben.

## JSON-Protokoll v1

Unter Windows `\\.\pipe\VectorRF-v1` zum Lesen und Schreiben öffnen. Pro Verbindung genau eine UTF-8-Zeile mit abschließendem LF senden, maximal 8192 Byte. Eine Antwortzeile bis LF lesen und schließen. Große Antworten können mehrere Lesevorgänge erfordern.

```json
{"method":"peaks","params":{"limit":5}}
```

Die Antwort enthält `version` mit Wert `1` und entweder `result` oder `error` mit `code` und `message`. Die CLI gibt bei Erfolg direkt `result` aus.

| Methode | Parameter und Ergebnis |
| --- | --- |
| `status` | Ohne Parameter. Liefert u. a. `active`, `running`, `ready`, `busy`, `access` und `run_id`. Gerätefehler stehen in `result.error`. |
| `spectrum` | Alle Werte in `dbfs` oder Ausschnitt mit `count` von 1 bis 16384 und optionalem `offset` ab 0. `points` ist die Gesamtzahl. |
| `peaks` | `limit` von 1 bis 100, Standard 10. `peaks` enthält `bin`, `hz` und `dbfs` in absteigender Pegelfolge. |
| `configure` | Mindestens eine Einstellung aus der folgenden Liste. |
| `start`, `stop` | Ohne Parameter. Geben den aktualisierten Status zurück. |

- `center_hz` und `span_hz` müssen einen Bereich innerhalb 70 MHz bis 6 GHz ergeben. Die minimale Breite hängt vom Messplan ab.
- `gain_db` ist ganzzahlig von 0 bis 70. `window` akzeptiert `hann` oder `rectangle`.
- `points` wählt Auto mit 0 oder eine Zielauflösung mit 2048, 4096, 8192 oder 16384 Punkten. Große Spans oder hohe Auflösung erfordern einen zeitversetzten Sweep. `fft_size` beschreibt die einzelne FFT.
- `flatness` akzeptiert `auto`, `off` und `guard`. Beispiel für Schutzbandbetrieb ist `python tools/vectorrf.py configure --flatness guard`. Auto korrigiert den relativen Randabfall in den gelieferten Pegeln. Schutzband kann einen zeitversetzten Sweep starten.
- Bei vollständiger Messung zeigen `edge_boost_db` die maximale Anhebung im Sichtbereich, `clock_hz` den FPGA-Takt, `oversampling` das Verhältnis von Takt zu FFT-Eingangsrate und `guard_bins` den kleinsten ungenutzten Außenbereich in Bins pro Seite. [Messverfahren und Grenzen](flatness.md)
- Im Live-Betrieb stehen `detector` mit `peak`, `negative`, `rms` oder `sample` und `trace` mit `write`, `max`, `min` oder `average` zur Verfügung.

Für die Frequenz eines Werts gilt `first_bin_hz + (offset + index) * bin_hz`. Ohne Ausschnitt ist `offset` null. `received_ms` ist die Empfangszeit der Anzeige in Unix-Millisekunden. `sweep=true` kennzeichnet zeitversetzt erfasste Teilbereiche. Die Abfragen liefern Momentaufnahmen. Zwischen Abfragen können Kurven übersprungen oder wiederholt werden. Nur Daten mit gleicher `run_id` und `frame_id` gehören zur selben Kurve. Für konsistente Auswertungen am besten das gesamte Spektrum auf einmal lesen.

Bei `not_ready` auf die erste vollständige Kurve warten. Bei `read_only`, `inactive` oder `busy` zuerst die Freigabe und den Messzustand prüfen. Fehlerhafte Eingaben liefern `bad_request`, `invalid_params`, `unknown_method` oder `rejected`. Die API stellt Spektren bereit. Roh-IQ, Audio und Protokollframes sind nicht enthalten.

## Tests ohne Board

Nach dem Einrichten der Python-Umgebung CMake erneut konfigurieren und die Tests mit `ctest --test-dir build -R "local_api|mcp_api" --output-on-failure` starten. Beide Tests verwenden `instrument_test` mit eigenem Endpunkt. `mcp_api` wird bei vorhandener `.local/mcp/Scripts/python.exe` registriert. Für andere Umgebungen `MCP_TEST_PYTHON` beim Konfigurieren auf den Interpreter mit installiertem MCP SDK setzen.
